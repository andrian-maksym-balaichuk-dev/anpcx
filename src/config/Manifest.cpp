#include <config/Manifest.h>

#include <core/Text.h>

#include <toml++/toml.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <format>
#include <limits>
#include <set>
#include <utility>
#include <vector>

namespace anpcx
{
	namespace
	{
		constexpr std::array Standards{ CppStandard::Cpp11, CppStandard::Cpp14, CppStandard::Cpp17,
			                            CppStandard::Cpp20, CppStandard::Cpp23, CppStandard::Cpp26 };
		constexpr std::array BuildTypes{ BuildType::Debug, BuildType::Release, BuildType::RelWithDebInfo, BuildType::MinSizeRel };

		bool IsAllOf(const std::string_view text, const std::string_view extra)
		{
			return std::ranges::all_of(text, [&](const char c) {
				return ((c >= 'a') && (c <= 'z')) || ((c >= 'A') && (c <= 'Z')) || ((c >= '0') && (c <= '9')) ||
				    extra.contains(c);
			});
		}

		// Drops a trailing comment, ignoring '#' inside a quoted string.
		std::string_view StripComment(const std::string_view line)
		{
			auto isQuoted = false;
			for (auto i = std::size_t{ 0 }; i < line.size(); ++i)
			{
				if (line.at(i) == '"')
				{
					isQuoted = !isQuoted;
				}
				if ((line.at(i) == '#') && !isQuoted)
				{
					return Trim(line.substr(0, i));
				}
			}
			return Trim(line);
		}

		std::unexpected<Error> FailAtLine(const std::size_t line, const std::string_view message)
		{
			return Fail({ .message = std::format("anpcx.toml:{}: {}", line, message),
			              .code = "invalid-manifest",
			              .file = "anpcx.toml",
			              .line = line });
		}

		std::unexpected<Error> FailAt(const toml::node& node, const std::string_view message)
		{
			return FailAtLine(node.source().begin.line, message);
		}

		std::unexpected<Error> Unsupported(const std::string_view key, const toml::node& node)
		{
			return FailAt(node, std::format("unsupported setting '{}' (or unsupported value)", key));
		}

		std::optional<std::string> Text(const toml::node& node)
		{
			return node.value_exact<std::string>();
		}

		// Relative and inside the project; no glob characters, because directories are searched with a glob.
		bool IsProjectPath(const std::string_view text)
		{
			const std::filesystem::path path{ text };
			return !text.empty() && !path.has_root_path() && !std::ranges::contains(path, "..") &&
			    (text.find_first_of(std::string_view{ "*?[\n\0", 5 }) == std::string_view::npos);
		}

		std::optional<std::vector<std::string>> ProjectPaths(const toml::node& node)
		{
			const auto* const list = node.as_array();
			if (list == nullptr)
			{
				return std::nullopt;
			}
			std::vector<std::string> paths;
			for (const auto& entry : *list)
			{
				const auto path = Text(entry);
				if (!path || !IsProjectPath(*path))
				{
					return std::nullopt;
				}
				paths.push_back(*path);
			}
			return paths;
		}

		Result<> ApplyProject(Manifest& manifest, const std::string_view key, const toml::node& node)
		{
			const auto text = Text(node);
			const auto standard = node.value_exact<std::int64_t>();
			if ((key == "name") && text && IsValidName(*text))
			{
				manifest.name = *text;
			}
			else if ((key == "version") && text)
			{
				manifest.version = *text;
			}
			else if ((key == "standard") && standard && std::ranges::contains(Standards, *standard, [](const CppStandard s) {
				         return static_cast<std::int64_t>(s);
			         }))
			{
				manifest.standard = static_cast<CppStandard>(*standard);
			}
			else if ((key == "mode") && ((text == "legacy") || (text == "native")))
			{
				manifest.buildOwner = (text == "native") ? BuildOwner::Native : BuildOwner::Legacy;
			}
			else if (const auto paths = ProjectPaths(node); ((key == "sources") || (key == "include")) && paths)
			{
				((key == "sources") ? manifest.sources : manifest.include) = *paths;
			}
			else
			{
				return Unsupported(key, node);
			}
			return {};
		}

		// "release" for BuildType::Release.
		BuildType ParseConfiguration(const std::string_view text)
		{
			const auto isSame = [&](const BuildType type) {
				return std::ranges::equal(ToString(type), text, [](const char name, const char given) {
					return static_cast<char>(std::tolower(static_cast<unsigned char>(name))) == given;
				});
			};
			const auto* const found = std::ranges::find_if(BuildTypes, isSame);
			return (found == BuildTypes.end()) ? BuildType::Default : *found;
		}

		Result<> ApplyBuild(Manifest& manifest, const std::string_view key, const toml::node& node)
		{
			const auto text = Text(node);
			const auto isAutomatic = text == "auto";
			if (const auto isCached = node.value_exact<bool>(); (key == "cache") && isCached)
			{
				manifest.cache = *isCached ? CachePolicy::Use : CachePolicy::Disabled;
			}
			else if (const auto jobs = node.value_exact<std::int64_t>();
			         (key == "jobs") && jobs && (*jobs > 0) && (*jobs <= std::numeric_limits<int>::max()))
			{
				manifest.jobs = static_cast<Jobs>(*jobs);
			}
			else if ((key == "configuration") && text && (ParseConfiguration(*text) != BuildType::Default))
			{
				manifest.buildType = ParseConfiguration(*text);
			}
			else if ((key == "system") && text && IsValidName(*text))
			{
				manifest.system = *text;
			}
			// A name with spaces, such as "Unix Makefiles"; it is one argument, so it needs no other check.
			else if ((key == "generator") && text && !text->empty())
			{
				manifest.generator = *text;
			}
			else if (!isAutomatic || !std::ranges::contains(std::array{ "jobs", "cache", "backend", "compiler" }, key))
			{
				return Unsupported(key, node);
			}
			return {};
		}

		Result<> ApplyToolchain(Manifest& /*manifest*/, const std::string_view key, const toml::node& node)
		{
			const auto text = Text(node);
			const auto isDefault = ((key == "profile") && (text == "native")) || ((key == "compiler") && (text == "auto"));
			return isDefault ? Result<>{} : Unsupported(key, node);
		}

		Result<> ApplyPackage(Manifest& manifest, const std::string_view key, const toml::node& node)
		{
			const auto text = Text(node);
			if (const auto mode = ParseResolutionMode(text.value_or("")); (key == "resolution") && mode)
			{
				manifest.resolution = *mode;
			}
			else if ((key == "dependencies") && ((text == "provider") || (text == "anpcx")))
			{
				manifest.dependencyOwner = (text == "anpcx") ? DependencyOwner::Anpcx : DependencyOwner::Provider;
			}
			else if ((key == "provider") && text && IsValidName(*text))
			{
				manifest.provider = *text;
			}
			else
			{
				return Unsupported(key, node);
			}
			return {};
		}

		Result<> ApplyDependency(Manifest& manifest, const std::string_view key, const toml::node& node)
		{
			const auto version = Text(node);
			if (!version || !IsValidName(key) || !IsValidVersion(*version))
			{
				return FailAt(node, "expected name = \"version\"");
			}
			manifest.dependencies[std::string{ key }] = *version;
			return {};
		}

		// These values become arguments and lines of generated files.
		bool IsSingleLine(const std::string_view text)
		{
			return text.find_first_of(std::string_view{ "\n\0", 2 }) == std::string_view::npos;
		}

		Result<ProviderSettings> ToSetting(const std::string_view key, const toml::node& node)
		{
			if (const auto* const table = node.as_table())
			{
				auto object = ProviderSettings::object();
				for (const auto& [name, value] : *table)
				{
					ANPCX_TRY(setting, ToSetting(name.str(), value));
					object[std::string{ name.str() }] = std::move(setting);
				}
				return object;
			}
			if (const auto* const list = node.as_array())
			{
				auto array = ProviderSettings::array();
				for (const auto& entry : *list)
				{
					ANPCX_TRY(setting, ToSetting(key, entry));
					array.push_back(std::move(setting));
				}
				return array;
			}
			if (const auto flag = node.value_exact<bool>())
			{
				return ProviderSettings(*flag);
			}
			if (const auto number = node.value_exact<std::int64_t>())
			{
				return ProviderSettings(*number);
			}
			if (const auto text = Text(node); text && IsSingleLine(*text))
			{
				return ProviderSettings(*text);
			}
			return Unsupported(key, node);
		}

		Result<> ApplyProvider(Manifest& manifest, const std::string_view key, const toml::node& node)
		{
			if (node.as_table() == nullptr)
			{
				return FailAt(node, std::format("expected a section [providers.{}]", key));
			}
			ANPCX_TRY(settings, ToSetting(key, node));
			manifest.providers[std::string{ key }] = std::move(settings);
			return {};
		}

		// [<category>.<id>]; which ids exist and what each takes is for the application to judge.
		template <std::size_t Category> Result<> ApplyTool(Manifest& manifest, const std::string_view key, const toml::node& node)
		{
			const auto section = std::format("{}.{}", ToolCategories[Category], key);
			if (node.as_table() == nullptr)
			{
				return FailAt(node, std::format("expected a section [{}]", section));
			}
			ANPCX_TRY(settings, ToSetting(key, node));
			manifest.tools[section] = std::move(settings);
			return {};
		}

		Result<> ApplyEnvironment(Manifest& manifest, const std::string_view name, const toml::node& node)
		{
			const auto* const table = node.as_table();
			if ((table == nullptr) || !IsValidName(name))
			{
				return FailAt(node, std::format("expected a section [environments.{}]", name));
			}
			auto& environment = manifest.environments[std::string{ name }];
			for (const auto& [key, value] : *table)
			{
				const auto text = Text(value);
				if (!text || text->empty())
				{
					return Unsupported(key.str(), value);
				}
				if ((key.str() == "configuration") && (ParseConfiguration(*text) != BuildType::Default))
				{
					environment.buildType = ParseConfiguration(*text);
				}
				else if (key.str() == "compiler")
				{
					environment.compiler = *text;
				}
				else if ((key.str() == "provider") && IsValidName(*text))
				{
					environment.provider = *text;
				}
				else if ((key.str() == "system") && IsValidName(*text))
				{
					environment.system = *text;
				}
				else if (key.str() == "generator")
				{
					environment.generator = *text;
				}
				else
				{
					return Unsupported(key.str(), value);
				}
			}
			return {};
		}

		// A target, alias or package, as CMake spells them: "calc::core".
		bool IsTargetName(const std::string_view name)
		{
			return !name.empty() && !name.starts_with('-') && !name.starts_with('.') && !name.starts_with(':') &&
			    IsAllOf(name, "_-.+:");
		}

		// A list of strings that each pass `isValid`.
		std::optional<std::vector<std::string>> Strings(const toml::node& node, bool (*isValid)(std::string_view))
		{
			const auto* const list = node.as_array();
			if (list == nullptr)
			{
				return std::nullopt;
			}
			std::vector<std::string> values;
			for (const auto& entry : *list)
			{
				const auto value = Text(entry);
				if (!value || !isValid(*value))
				{
					return std::nullopt;
				}
				values.push_back(*value);
			}
			return values;
		}

		// One argument of a generated file.
		bool IsArgument(const std::string_view text)
		{
			return !text.empty() && (text.find_first_of(std::string_view{ "\n\0", 2 }) == std::string_view::npos);
		}

		struct UsageKey
		{
			std::string_view name;
			std::vector<std::string> Usage::* member;
			bool (*isValid)(std::string_view);
		};

		constexpr std::array UsageKeys{ UsageKey{ .name = "include", .member = &Usage::include, .isValid = IsProjectPath },
			                            UsageKey{ .name = "defines", .member = &Usage::defines, .isValid = IsArgument },
			                            UsageKey{ .name = "compile-options", .member = &Usage::compileOptions, .isValid = IsArgument },
			                            UsageKey{ .name = "link-options", .member = &Usage::linkOptions, .isValid = IsArgument },
			                            UsageKey{ .name = "link", .member = &Usage::link, .isValid = IsTargetName } };

		constexpr std::array TargetTypes{ std::pair{ "executable", TargetType::Executable },
			                              std::pair{ "static", TargetType::Static },
			                              std::pair{ "shared", TargetType::Shared }, std::pair{ "object", TargetType::Object },
			                              std::pair{ "interface", TargetType::Interface } };

		// "public-defines" is `defines` of `exported`.
		bool ApplyUsage(Target& target, std::string_view key, const toml::node& node)
		{
			auto* usage = &target.own;
			for (const auto& [prefix, other] : { std::pair{ std::string_view{ "private-" }, &target.own },
			                                     std::pair{ std::string_view{ "public-" }, &target.exported },
			                                     std::pair{ std::string_view{ "interface-" }, &target.consumers } })
			{
				if (key.starts_with(prefix))
				{
					key.remove_prefix(prefix.size());
					usage = other;
				}
			}
			const auto* const found = std::ranges::find(UsageKeys, key, &UsageKey::name);
			const auto values = (found == UsageKeys.end()) ? std::nullopt : Strings(node, found->isValid);
			if (values)
			{
				usage->*(found->member) = *values;
			}
			return values.has_value();
		}

		bool ApplyTargetKey(Target& target, const std::string_view key, const toml::node& node)
		{
			if (key == "type")
			{
				const auto text = Text(node);
				const auto* const found =
				    std::ranges::find_if(TargetTypes, [&](const auto& type) { return text == type.first; });
				if (found == TargetTypes.end())
				{
					return false;
				}
				target.type = found->second;
				return true;
			}
			if (key == "test")
			{
				const auto isTest = node.value_exact<bool>();
				target.isTest = isTest.value_or(false);
				return isTest.has_value();
			}
			if (key == "sources")
			{
				const auto paths = ProjectPaths(node);
				target.sources = paths.value_or(std::vector<std::string>{});
				return paths.has_value();
			}
			if (key == "aliases")
			{
				const auto names = Strings(node, IsTargetName);
				target.aliases = names.value_or(std::vector<std::string>{});
				return names.has_value();
			}
			return ApplyUsage(target, key, node);
		}

		Result<> ApplyTarget(Manifest& manifest, const std::string_view name, const toml::node& node)
		{
			const auto* const table = node.as_table();
			if ((table == nullptr) || !IsValidName(name))
			{
				return FailAt(node, std::format("expected a section [target.{}]", name));
			}
			Target target{ .name = std::string{ name } };
			for (const auto& [key, value] : *table)
			{
				if (!ApplyTargetKey(target, key.str(), value))
				{
					return Unsupported(key.str(), value);
				}
			}
			const auto isInterface = target.type == TargetType::Interface;
			if (isInterface != target.sources.empty())
			{
				return FailAt(node, std::format("target {}: {}", name, isInterface ? "an interface library has no sources" : "it needs sources"));
			}
			const auto hasOwn = std::ranges::any_of(UsageKeys, [&](const UsageKey& key) {
				return !(target.own.*(key.member)).empty() || !(target.exported.*(key.member)).empty();
			});
			if (isInterface && hasOwn)
			{
				return FailAt(node, std::format("target {}: an interface library takes only interface- settings", name));
			}
			if (target.isTest && (target.type != TargetType::Executable))
			{
				return FailAt(node, std::format("target {}: only an executable can be a test", name));
			}
			manifest.targets.push_back(std::move(target));
			return {};
		}

		// Names must be unambiguous, or a link could mean two things.
		Result<> CheckTargets(const Manifest& manifest)
		{
			if (manifest.targets.empty())
			{
				return {};
			}
			if (!manifest.sources.empty() || !manifest.include.empty())
			{
				return Fail("anpcx.toml: with [target.<name>], sources and include belong to the targets, not to [project]");
			}
			std::set<std::string> names;
			for (const auto& [name, version] : manifest.dependencies) { names.insert(name); }
			for (const auto& target : manifest.targets)
			{
				auto own = target.aliases;
				own.push_back(target.name);
				for (const auto& name : own)
				{
					if (!names.insert(name).second)
					{
						return Fail("anpcx.toml: two targets or dependencies are named " + name);
					}
				}
			}
			return {};
		}

		struct Section
		{
			std::string_view name;
			Result<> (*apply)(Manifest&, std::string_view, const toml::node&);
		};

		constexpr std::array Sections{ Section{ .name = "project", .apply = ApplyProject },
			                           Section{ .name = "dependencies", .apply = ApplyDependency },
			                           Section{ .name = "package", .apply = ApplyPackage },
			                           Section{ .name = "build", .apply = ApplyBuild },
			                           Section{ .name = "toolchain", .apply = ApplyToolchain },
			                           Section{ .name = "providers", .apply = ApplyProvider },
			                           Section{ .name = ToolCategories[0], .apply = ApplyTool<0> },
			                           Section{ .name = ToolCategories[1], .apply = ApplyTool<1> },
			                           Section{ .name = ToolCategories[2], .apply = ApplyTool<2> },
			                           Section{ .name = ToolCategories[3], .apply = ApplyTool<3> },
			                           Section{ .name = "target", .apply = ApplyTarget },
			                           Section{ .name = "environments", .apply = ApplyEnvironment } };

		// Without requiring a name, which a single file does not need.
		Result<Manifest> ReadManifest(const std::string_view text)
		{
			const auto parsed = toml::parse(text);
			if (!parsed)
			{
				const auto& error = parsed.error();
				return FailAtLine(error.source().begin.line, error.description());
			}
			Manifest manifest;
			for (const auto& [name, node] : parsed.table())
			{
				const auto* const section = std::ranges::find(Sections, name.str(), &Section::name);
				const auto* const table = node.as_table();
				if ((section == Sections.end()) || (table == nullptr))
				{
					return FailAt(node, std::format("unknown section [{}]", name.str()));
				}
				for (const auto& [key, value] : *table) { ANPCX_CHECK(section->apply(manifest, key.str(), value)); }
			}
			ANPCX_CHECK(CheckTargets(manifest));
			return manifest;
		}

		std::string JoinLines(const std::vector<std::string>& lines)
		{
			std::string text;
			for (const auto& line : lines) { text += line + '\n'; }
			return text;
		}
	}

	bool IsValidName(const std::string_view name)
	{
		return !name.empty() && !name.starts_with('-') && !name.starts_with('.') && IsAllOf(name, "_-.+");
	}

	bool IsValidVersion(const std::string_view version)
	{
		return !version.empty() && IsAllOf(version, "_-.+*<>=~^ ,|");
	}

	Result<PackageSpec> ParsePackageSpec(const std::string_view spec)
	{
		const auto at = spec.find('@');
		PackageSpec package{ .name = std::string{ spec.substr(0, at) }, .version = "*" };
		if (at != std::string_view::npos)
		{
			package.version = spec.substr(at + 1);
		}
		if (!IsValidName(package.name) || !IsValidVersion(package.version))
		{
			return Fail(std::format("invalid package spec: {}", spec), ErrorKind::Usage);
		}
		return package;
	}

	Result<> UseEnvironment(Manifest& manifest, const std::string_view name)
	{
		const std::string wanted{ name.empty() ? DefaultEnvironment : name };
		const auto found = manifest.environments.find(wanted);
		if (found == manifest.environments.end())
		{
			if (name.empty())
			{
				return {};
			}
			std::string known;
			for (const auto& [other, environment] : manifest.environments) { known += ' ' + other; }
			return Fail("anpcx.toml has no environment " + wanted + (known.empty() ? "" : "; it has:" + known), ErrorKind::Usage);
		}
		const auto& environment = found->second;
		for (const auto& [from, into] :
		     { std::pair{ &environment.provider, &manifest.provider }, std::pair{ &environment.system, &manifest.system },
		       std::pair{ &environment.generator, &manifest.generator } })
		{
			if (!from->empty())
			{
				*into = *from;
			}
		}
		if (environment.buildType != BuildType::Default)
		{
			manifest.buildType = environment.buildType;
		}
		return {};
	}

	Result<Manifest> ParseManifest(const std::string_view text)
	{
		ANPCX_TRY(manifest, ReadManifest(text));
		if (manifest.name.empty())
		{
			return Fail("anpcx.toml: [project] name is required");
		}
		return std::move(manifest);
	}

	Result<Manifest> ParseScriptMetadata(const std::string_view source)
	{
		std::string block;
		auto isInside = false;
		for (const auto line : SplitLines(source))
		{
			const auto text = Trim(line);
			if (!isInside)
			{
				isInside = text == "// /// script";
				continue;
			}
			if (text == "// ///")
			{
				ANPCX_TRY(manifest, ReadManifest(block));
				if (!manifest.targets.empty() || !manifest.sources.empty() || !manifest.include.empty() ||
				    !manifest.environments.empty() || !manifest.tools.empty() || (manifest.buildOwner != BuildOwner::Unspecified) ||
				    (manifest.dependencyOwner != DependencyOwner::Unspecified))
				{
					return Fail("script metadata: targets, sources, environments, tool tables and ownership belong to anpcx.toml projects");
				}
				return std::move(manifest);
			}
			if (!text.starts_with("//"))
			{
				return Fail("script metadata: every line until `// ///` must be a comment");
			}
			block += text.substr(2);
			block += '\n';
		}
		if (isInside)
		{
			return Fail("script metadata: missing closing `// ///`");
		}
		return ReadManifest(block);
	}

	Result<std::string> EditDependency(const std::string_view text, const std::string& name, const std::optional<std::string>& version)
	{
		std::vector<std::string> lines;
		auto isInDependencies = false;
		auto isDone = false;
		std::optional<std::size_t> insertAt;
		const auto entry = [&] { return name + " = \"" + version.value_or("") + "\""; };
		for (const auto raw : SplitLines(text))
		{
			const auto line = StripComment(raw);
			const auto isHeader = line.starts_with('[');
			if (isHeader)
			{
				isInDependencies = line == "[dependencies]";
			}
			const auto key = Trim(line.substr(0, line.find('=')));
			const auto isEntry = !isHeader && isInDependencies && ((key == name) || (key == '"' + name + '"'));
			if (!isEntry)
			{
				lines.emplace_back(raw);
			}
			else if (version)
			{
				lines.push_back(entry());
			}
			isDone = isDone || isEntry;
			if (isInDependencies && !line.empty())
			{
				insertAt = lines.size();
			}
		}
		if (!isDone && version)
		{
			if (!insertAt)
			{
				lines.emplace_back("");
				lines.emplace_back("[dependencies]");
				insertAt = lines.size();
			}
			lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(*insertAt), entry());
		}
		// TOML has other ways to write the same table, such as `dependencies = { fmt = "1" }`.
		auto edited = JoinLines(lines);
		ANPCX_TRY(manifest, ParseManifest(text));
		auto wanted = manifest.dependencies;
		wanted.erase(name);
		if (version)
		{
			wanted[name] = *version;
		}
		if (const auto result = ParseManifest(edited); !result || (result->dependencies != wanted))
		{
			return Fail("cannot edit " + name + " in anpcx.toml; write it under [dependencies] by hand");
		}
		return edited;
	}

	Result<std::string> EditBuildSetting(const std::string_view text, const std::string& key, const std::string& value)
	{
		std::vector<std::string> lines;
		const auto entry = key + " = " + value;
		auto isInBuild = false;
		auto isDone = false;
		std::optional<std::size_t> header;
		for (const auto raw : SplitLines(text))
		{
			const auto line = StripComment(raw);
			if (line.starts_with('['))
			{
				isInBuild = line == "[build]";
			}
			const auto isEntry = isInBuild && (Trim(line.substr(0, line.find('='))) == key);
			lines.emplace_back(isEntry ? entry : std::string{ raw });
			if (line == "[build]")
			{
				header = lines.size();
			}
			isDone = isDone || isEntry;
		}
		if (!isDone && header)
		{
			lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(*header), entry);
		}
		else if (!isDone)
		{
			lines.insert(lines.end(), { "", "[build]", entry });
		}
		auto edited = JoinLines(lines);
		if (!ParseManifest(edited))
		{
			return Fail("cannot set " + key + " in anpcx.toml; write it under [build] by hand");
		}
		return edited;
	}
}
