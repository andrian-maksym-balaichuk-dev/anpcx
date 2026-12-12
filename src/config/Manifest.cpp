#include <config/Manifest.h>

#include <core/Text.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <format>
#include <vector>

namespace anpcx
{
	namespace
	{
		constexpr std::array Sections{ std::string_view{ "project" }, std::string_view{ "dependencies" },
			                           std::string_view{ "build" }, std::string_view{ "toolchain" } };
		constexpr std::array Standards{ CppStandard::Cpp11, CppStandard::Cpp14, CppStandard::Cpp17,
			                            CppStandard::Cpp20, CppStandard::Cpp23, CppStandard::Cpp26 };

		struct Value
		{
			std::string_view text;
			bool isString{ false };
			std::optional<int> integer;
		};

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

		Result<Value> ParseValue(std::string_view text)
		{
			Value value;
			value.isString = (text.size() >= 2) && text.starts_with('"') && text.ends_with('"');
			if (value.isString)
			{
				text = text.substr(1, text.size() - 2);
			}
			if (text.contains('"') || text.contains('\\'))
			{
				return Fail("escapes are not supported");
			}
			value.text = text;
			auto integer = 0;
			// from_chars takes a pointer range.
			// NOLINTBEGIN(bugprone-suspicious-stringview-data-usage,cppcoreguidelines-pro-bounds-pointer-arithmetic)
			const auto* const end = text.data() + text.size();
			const auto [parsed, status] = std::from_chars(text.data(), end, integer);
			// NOLINTEND(bugprone-suspicious-stringview-data-usage,cppcoreguidelines-pro-bounds-pointer-arithmetic)
			if (!value.isString && !text.empty() && (status == std::errc{}) && (parsed == end))
			{
				value.integer = integer;
			}
			return value;
		}

		Result<> ApplyProject(Manifest& manifest, const std::string_view key, const Value& value)
		{
			if ((key == "name") && value.isString && IsValidName(value.text))
			{
				manifest.name = value.text;
			}
			else if ((key == "version") && value.isString)
			{
				manifest.version = value.text;
			}
			else if ((key == "standard") && value.integer && std::ranges::contains(Standards, *value.integer, [](const CppStandard s) {
				         return static_cast<int>(s);
			         }))
			{
				manifest.standard = static_cast<CppStandard>(*value.integer);
			}
			else
			{
				return Fail(std::format("unsupported setting '{}' (or unsupported value)", key));
			}
			return {};
		}

		// Settings from the specification that only accept their default for now.
		bool IsDefaultOnly(const std::string_view section, const std::string_view key, const std::string_view value)
		{
			if (section == "toolchain")
			{
				return (key == "profile") && (value == "native");
			}
			return ((key == "jobs") || (key == "backend") || (key == "compiler")) && (value == "auto");
		}

		Result<> ApplyBuild(Manifest& manifest, const std::string_view key, const Value& value)
		{
			const auto isBoolean = !value.isString && ((value.text == "true") || (value.text == "false"));
			if ((key == "cache") && isBoolean)
			{
				manifest.cache = (value.text == "true") ? CachePolicy::Use : CachePolicy::Disabled;
			}
			else if ((key == "jobs") && value.integer && (*value.integer > 0))
			{
				manifest.jobs = static_cast<Jobs>(*value.integer);
			}
			else if (!IsDefaultOnly("build", key, value.text))
			{
				return Fail(std::format("unsupported setting '{}' (or unsupported value)", key));
			}
			return {};
		}

		Result<> Apply(Manifest& manifest, const std::string_view section, const std::string_view line)
		{
			const auto equals = line.find('=');
			if (equals == std::string_view::npos)
			{
				return Fail("expected key = value");
			}
			const auto key = Trim(line.substr(0, equals));
			ANPCX_TRY(value, ParseValue(Trim(line.substr(equals + 1))));
			if (section == "project")
			{
				return ApplyProject(manifest, key, value);
			}
			if (section == "build")
			{
				return ApplyBuild(manifest, key, value);
			}
			if (section == "dependencies")
			{
				if (!value.isString || !IsValidName(key) || !IsValidVersion(value.text))
				{
					return Fail("expected name = \"version\"");
				}
				manifest.dependencies[std::string{ key }] = value.text;
				return {};
			}
			if (!IsDefaultOnly(section, key, value.text))
			{
				return Fail(std::format("unsupported setting '{}' (or unsupported value)", key));
			}
			return {};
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

	Result<Manifest> ParseManifest(const std::string_view text)
	{
		Manifest manifest;
		std::string_view section;
		auto number = 0;
		for (const auto raw : SplitLines(text))
		{
			++number;
			const auto line = StripComment(raw);
			if (line.empty())
			{
				continue;
			}
			if (line.starts_with('['))
			{
				section = line.ends_with(']') ? line.substr(1, line.size() - 2) : std::string_view{};
				if (!std::ranges::contains(Sections, section))
				{
					return Fail(std::format("anpcx.toml:{}: unknown section {}", number, line));
				}
				continue;
			}
			if (const auto applied = Apply(manifest, section, line); !applied)
			{
				return Fail(std::format("anpcx.toml:{}: {}", number, applied.error().message));
			}
		}
		if (manifest.name.empty())
		{
			return Fail("anpcx.toml: [project] name is required");
		}
		return manifest;
	}

	Result<Manifest> ParseScriptMetadata(const std::string_view source)
	{
		std::string block{ "[project]\nname = \"script\"\n" };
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
				return ParseManifest(block);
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
		return ParseManifest(block);
	}

	std::string EditDependency(const std::string_view text, const std::string& name, const std::optional<std::string>& version)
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
			const auto isEntry = !isHeader && isInDependencies && (Trim(line.substr(0, line.find('='))) == name);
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
		return JoinLines(lines);
	}
}
