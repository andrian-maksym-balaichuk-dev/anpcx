#include <build/systems/meson/Project.h>

#include <platform/FileSystem.h>

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Names = std::vector<std::string>;

		std::string Quote(const std::string_view text)
		{
			std::string quoted{ '\'' };
			for (const auto c : text)
			{
				if ((c == '\'') || (c == '\\'))
				{
					quoted += '\\';
				}
				quoted += c;
			}
			return quoted + '\'';
		}

		std::string List(const Names& values)
		{
			std::string text{ "[" };
			for (const auto& value : values) { text += value + ", "; }
			return text + "]";
		}

		std::string Quoted(const Names& values)
		{
			Names quoted;
			for (const auto& value : values) { quoted.push_back(Quote(value)); }
			return List(quoted);
		}

		// Meson takes no patterns, so directories are listed here; the file is rewritten only when the list changes.
		Result<Names> Sources(const fs::path& root, const Names& entries, const bool isListed)
		{
			Names files;
			for (const auto& entry : entries)
			{
				const auto path = (root / entry).lexically_normal();
				std::error_code error;
				if (fs::is_regular_file(path, error))
				{
					files.push_back(path.generic_string());
					continue;
				}
				if (!fs::is_directory(path, error))
				{
					if (isListed)
					{
						return Fail("anpcx.toml: sources: there is no " + entry);
					}
					continue;
				}
				Names found;
				for (fs::recursive_directory_iterator it{ path, error }, end; !error && (it != end); it.increment(error))
				{
					const auto name = it->path().filename().string();
					if (it->is_directory(error) && ((name == ".anpcx") || (name == "CMakeFiles")))
					{
						it.disable_recursion_pending();
					}
					const auto extension = it->path().extension();
					if ((extension == ".c") || (extension == ".cc") || (extension == ".cpp") || (extension == ".cxx"))
					{
						found.push_back(it->path().generic_string());
					}
				}
				std::ranges::sort(found);
				files.insert(files.end(), found.begin(), found.end());
			}
			return files;
		}

		// The pieces of one declare_dependency() or build target.
		struct Parts
		{
			Names include;
			Names compile;
			Names link;
			Names dependencies; /**< Meson expressions */
			Names libraries;    /**< variables of libraries to link */
		};

		class Writer
		{
		public:
			Writer(const fs::path& root, const Manifest& manifest) : m_root{ root }, m_manifest{ manifest } {}

			Result<std::string> Write()
			{
				for (std::size_t i{ 0 }; i < m_manifest.targets.size(); ++i)
				{
					ANPCX_CHECK(Declare(i));
				}
				return std::move(m_text);
			}

		private:
			[[nodiscard]] std::optional<std::size_t> Find(const std::string& name) const
			{
				for (std::size_t i{ 0 }; i < m_manifest.targets.size(); ++i)
				{
					const auto& target = m_manifest.targets[i];
					if ((target.name == name) || std::ranges::contains(target.aliases, name))
					{
						return i;
					}
				}
				return std::nullopt;
			}

			// What one link name adds: a target of the manifest, a system library or a dependency of the provider.
			Result<> Link(const Target& target, const std::string& name, Parts& parts)
			{
				constexpr std::string_view System{ "system:" };
				constexpr std::string_view Dependency{ "dependency:" };
				if (name.starts_with(System))
				{
					parts.dependencies.push_back(
					    "meson.get_compiler('cpp').find_library(" + Quote(name.substr(System.size())) + ")");
					return {};
				}
				const auto isDependency = name.starts_with(Dependency);
				const auto wanted = isDependency ? name.substr(Dependency.size()) : name;
				if (const auto found = isDependency ? std::nullopt : Find(wanted))
				{
					ANPCX_CHECK(Declare(*found));
					parts.dependencies.push_back("dep" + std::to_string(*found));
					return {};
				}
				if (!m_manifest.dependencies.contains(wanted))
				{
					return Fail("anpcx.toml: target " + target.name + " links " + wanted + ", which is neither a target nor a dependency");
				}
				parts.dependencies.push_back("dependency(" + Quote(wanted) + ")");
				return {};
			}

			Result<> Add(const Target& target, const Usage& usage, Parts& parts)
			{
				for (const auto& entry : usage.include)
				{
					parts.include.push_back((m_root / entry).lexically_normal().generic_string());
				}
				for (const auto& define : usage.defines) { parts.compile.push_back("-D" + define); }
				parts.compile.insert(parts.compile.end(), usage.compileOptions.begin(), usage.compileOptions.end());
				parts.link.insert(parts.link.end(), usage.linkOptions.begin(), usage.linkOptions.end());
				for (const auto& name : usage.link) { ANPCX_CHECK(Link(target, name, parts)); }
				return {};
			}

			// `dep<i>` is what linking the target hands on; declared once, after everything it links.
			Result<> Declare(const std::size_t index)
			{
				const auto& target = m_manifest.targets[index];
				if (m_declared.contains(index))
				{
					return {};
				}
				if (!m_declaring.insert(index).second)
				{
					return Fail("anpcx.toml: target " + target.name + " links itself through other targets");
				}
				Parts own;
				ANPCX_CHECK(Add(target, target.own, own));
				ANPCX_CHECK(Add(target, target.exported, own));
				Parts handedOn;
				ANPCX_CHECK(Add(target, target.exported, handedOn));
				ANPCX_CHECK(Add(target, target.consumers, handedOn));
				const auto id = std::to_string(index);
				const auto variable = "t" + id;
				std::string extra;
				if (target.type != TargetType::Interface)
				{
					ANPCX_TRY(sources, Sources(m_root, target.sources, true));
					extra = Build(target, variable, sources, own);
					// A static or object library is not linked yet, so whoever links it needs what it links.
					if ((target.type == TargetType::Static) || (target.type == TargetType::Object))
					{
						handedOn.dependencies.insert(handedOn.dependencies.end(), own.dependencies.begin(), own.dependencies.end());
					}
				}
				std::string declaration = "dep" + id + " = declare_dependency(compile_args: " + Quoted(handedOn.compile) +
				    ", link_args: " + Quoted(handedOn.link) + ", dependencies: " + List(handedOn.dependencies) +
				    ", include_directories: include_directories(" + Quoted(handedOn.include) + ")";
				if ((target.type == TargetType::Static) || (target.type == TargetType::Shared))
				{
					declaration += ", link_with: " + variable;
				}
				else if (target.type == TargetType::Object)
				{
					declaration += ", objects: " + variable + ".extract_all_objects(recursive: false)";
				}
				m_text += extra + declaration + ")\n";
				m_declared.insert(index);
				return {};
			}

			[[nodiscard]] static std::string
			Build(const Target& target, const std::string& variable, const Names& sources, const Parts& parts)
			{
				const std::string_view function{ (target.type == TargetType::Executable) ? "executable" :
					    (target.type == TargetType::Shared)                              ? "shared_library" :
					                                                                       "static_library" };
				auto text = variable + " = " + std::string{ function } + "(" + Quote(target.name) + ", files(" + Quoted(sources) +
				    "), include_directories: include_directories(" + Quoted(parts.include) + "), c_args: " + Quoted(parts.compile) +
				    ", cpp_args: " + Quoted(parts.compile) + ", link_args: " + Quoted(parts.link) +
				    ", dependencies: " + List(parts.dependencies);
				// An object library only lends its objects.
				text += (target.type == TargetType::Object) ? ")\n" : ", install: true)\n";
				if (target.isTest)
				{
					text += "test(" + Quote(target.name) + ", " + variable + ")\n";
				}
				return text;
			}

			const fs::path& m_root;    // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
			const Manifest& m_manifest; // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
			std::string m_text;
			std::set<std::size_t> m_declaring;
			std::set<std::size_t> m_declared;
		};

		// The form without [target.<name>]: one executable of the project's name.
		Result<std::string> OneExecutable(const fs::path& root, const Manifest& manifest)
		{
			ANPCX_TRY(
			    sources,
			    Sources(root, manifest.sources.empty() ? Names{ "src" } : manifest.sources, !manifest.sources.empty()));
			auto include = manifest.include;
			std::error_code error;
			if (include.empty() && fs::is_directory(root / "include", error))
			{
				include = { "include" };
			}
			for (auto& entry : include) { entry = (root / entry).lexically_normal().generic_string(); }
			Names dependencies;
			for (const auto& [name, version] : manifest.dependencies) { dependencies.push_back("dependency(" + Quote(name) + ")"); }
			return "executable(" + Quote(manifest.name) + ", files(" + Quoted(sources) + "), include_directories: include_directories(" +
			    Quoted(include) + "), dependencies: " + List(dependencies) + ", install: true)\n";
		}
	}

	Result<fs::path> GenerateMesonBuild(const Project& project, const std::string& directory)
	{
		if (!project.manifest)
		{
			return Fail("there is no anpcx.toml to generate from");
		}
		const auto& manifest = *project.manifest;
		auto text = "# Generated by anpcx from anpcx.toml. Do not edit.\nproject(" + Quote(manifest.name) +
		    ", 'c', 'cpp', meson_version: '>=1.1', default_options: ['cpp_std=c++" +
		    std::to_string(std::to_underlying(manifest.standard)) + "'])\n";
		if (manifest.targets.empty())
		{
			ANPCX_TRY(one, OneExecutable(project.root, manifest));
			text += one;
		}
		else
		{
			ANPCX_TRY(targets, (Writer{ project.root, manifest }.Write()));
			text += targets;
		}
		const auto destination = project.state / directory;
		ANPCX_CHECK(WriteFile(destination / "meson.build", text));
		return destination;
	}
}
