#include <workspace/Project.h>

#include <artifact/Cache.h>
#include <core/Hash.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr std::size_t IdentityLength{ 16 };

		fs::path StateDirectory(const fs::path& root)
		{
			auto state = root / ".anpcx";
			if (!IsWritable(root) && !IsWritable(state))
			{
				state = CacheRoot() / "projects" / Sha256(root.string()).substr(0, IdentityLength);
			}
			return state;
		}

		fs::path FindRoot(const fs::path& from, const std::span<const std::string_view> buildFiles)
		{
			std::vector<fs::path> outermost(buildFiles.size());
			const auto preferred = [&] {
				const auto found = std::ranges::find_if(outermost, [](const auto& path) { return !path.empty(); });
				return (found == outermost.end()) ? fs::path{} : *found;
			};
			for (auto directory = from;; directory = directory.parent_path())
			{
				if (fs::exists(directory / "anpcx.toml"))
				{
					return directory;
				}
				for (auto i = std::size_t{ 0 }; i < buildFiles.size(); ++i)
				{
					if (fs::exists(directory / buildFiles[i]))
					{
						outermost[i] = directory;
					}
				}
				if (fs::exists(directory / ".git"))
				{
					return preferred();
				}
				if (directory == directory.root_path())
				{
					break;
				}
			}
			// Without a repository boundary, never climb into a directory that may be unrelated.
			const auto isHere = [&](const std::string_view file) { return fs::exists(from / file); };
			return std::ranges::any_of(buildFiles, isHere) ? from : fs::path{};
		}
		std::optional<std::string> ReferencedValue(const ProviderSettings& value, const fs::path& root)
		{
			if (!value.is_object() || (value.size() != 1) || !value.begin()->is_string())
			{
				return std::nullopt;
			}
			const auto source = value.begin()->get<std::string>();
			if (value.contains("from-env") && !source.empty() && !source.contains('='))
			{
				return GetEnvironment(source);
			}
			std::error_code error;
			if (!value.contains("file") || !fs::is_regular_file(root / source, error))
			{
				return std::nullopt;
			}
			auto text = ReadFile(root / source);
			if (text && text->ends_with('\n'))
			{
				text->resize(text->size() - (text->ends_with("\r\n") ? 2 : 1));
			}
			if (!text || text->contains('\0') || text->contains('\r') || text->contains('\n'))
			{
				return std::nullopt;
			}
			return text;
		}
	}

	Result<> ResolveSettings(Manifest& manifest, const fs::path& root)
	{
		for (auto* const tables : { &manifest.providers, &manifest.tools })
		{
			for (auto& [section, settings] : *tables)
			{
				if (!settings.contains("env"))
				{
					continue;
				}
				auto& variables = settings.at("env");
				if (!variables.is_object())
				{
					return Fail(section + ".env must be a table");
				}
				for (auto it = variables.begin(); it != variables.end(); ++it)
				{
					const auto& name = it.key();
					if (name.empty() || name.contains('='))
					{
						return Fail(section + ".env has an invalid variable name");
					}
					if (it->is_string())
					{
						continue;
					}
					auto resolved = ReferencedValue(*it, root);
					if (!resolved)
					{
						return Fail(std::format("{}.env.{} needs a string, a readable single-line file or a from-env reference", section, name));
					}
					*it = std::move(*resolved);
				}
			}
		}
		return {};
	}

	Result<> PrepareState(const Project& project)
	{
		std::error_code error;
		std::filesystem::create_directories(project.state, error);
		if (error)
		{
			return Fail("cannot create " + project.state.string() + ": " + error.message());
		}
		return WriteFile(project.state / ".gitignore", "*\n");
	}

	Result<Project> FindProject(const fs::path& from, const std::span<const std::string_view> buildFiles, const BuildOwner asked)
	{
		Project project{ .root = FindRoot(from, buildFiles) };
		if (project.root.empty())
		{
			return Fail(
			    { .message =
			          "no project here: expected anpcx.toml or CMakeLists.txt. See `anpcx inspect`, or `anpcx init`",
			      .code = "no-project",
			      .suggestion = { "anpcx", "init" } });
		}
		if (const auto text = ReadFile(project.root / "anpcx.toml"))
		{
			ANPCX_TRY(manifest, ParseManifest(*text));
			ANPCX_CHECK(ResolveSettings(manifest, project.root));
			project.manifest = std::move(manifest);
		}
		for (const auto file : buildFiles)
		{
			if (fs::exists(project.root / file))
			{
				project.markers.emplace_back(file);
			}
		}
		const auto manifest = project.manifest.value_or(Manifest{});
		auto build = (asked == BuildOwner::Unspecified) ? manifest.buildOwner : asked;
		if (build == BuildOwner::Unspecified)
		{
			build = project.markers.empty() ? BuildOwner::Native : BuildOwner::Legacy;
		}
		if ((build == BuildOwner::Native) && !project.manifest)
		{
			return Fail("there is no anpcx.toml to build natively from");
		}
		if ((build == BuildOwner::Legacy) && project.markers.empty())
		{
			return Fail("there is no build file of the project's own for a legacy build");
		}
		project.build = build;
		project.dependencies = manifest.dependencyOwner;
		if (project.dependencies == DependencyOwner::Unspecified)
		{
			project.dependencies = (build == BuildOwner::Native) ? DependencyOwner::Anpcx : DependencyOwner::Provider;
		}
		project.state = StateDirectory(project.root);
		return project;
	}
}
