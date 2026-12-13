#include <build/systems/cmake/Preset.h>

#include <platform/Environment.h>
#include <platform/FileSystem.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace anpcx
{
	namespace
	{
		using Json = nlohmann::json;
		using Presets = std::map<std::string, Json>;

		struct Macros
		{
			std::filesystem::path sourceDirectory;
			std::string presetName;
			const std::map<std::string, Json>* environment{ nullptr }; // the preset's
		};

		std::optional<std::string> Expansion(const std::string_view macro, const Macros& macros)
		{
			if (macro == "${sourceDir}")
			{
				return macros.sourceDirectory.string();
			}
			if (macro == "${sourceParentDir}")
			{
				return macros.sourceDirectory.parent_path().string();
			}
			if (macro == "${sourceDirName}")
			{
				return macros.sourceDirectory.filename().string();
			}
			if (macro == "${presetName}")
			{
				return macros.presetName;
			}
			if (macro == "${dollar}")
			{
				return "$";
			}
			const auto open = macro.find('{');
			const auto kind = macro.substr(0, open);
			const std::string name{ macro.substr(open + 1, macro.size() - open - 2) };
			if ((kind == "$env") && (macros.environment != nullptr))
			{
				if (const auto own = macros.environment->find(name); (own != macros.environment->end()) && own->second.is_string())
				{
					return own->second.get<std::string>();
				}
			}
			return ((kind == "$env") || (kind == "$penv")) ? std::optional{ GetEnvironment(name) } : std::nullopt;
		}

		// A macro anpcx does not know is left as written, so that nothing is guessed.
		std::string Expand(const std::string& text, const Macros& macros)
		{
			std::string expanded;
			std::size_t at{ 0 };
			while (at < text.size())
			{
				const auto start = text.find('$', at);
				const auto open = (start == std::string::npos) ? start : text.find('{', start);
				const auto end = (open == std::string::npos) ? open : text.find('}', open);
				if (end == std::string::npos)
				{
					break;
				}
				const auto macro = std::string_view{ text }.substr(start, end - start + 1);
				expanded += text.substr(at, start - at);
				expanded += Expansion(macro, macros).value_or(std::string{ macro });
				at = end + 1;
			}
			return expanded + text.substr(std::min(at, text.size()));
		}

		// False when a file, or one it includes, cannot be read.
		bool ReadPresets(const std::filesystem::path& file, const std::filesystem::path& root, std::set<std::filesystem::path>& read, Presets& presets)
		{
			if (!read.insert(file.lexically_normal()).second)
			{
				return true;
			}
			const auto document = Json::parse(ReadFile(file).value_or(""), nullptr, false);
			if (!document.is_object())
			{
				return false;
			}
			auto isRead = true;
			for (const auto& preset : document.value("configurePresets", Json::array()))
			{
				if (preset.is_object() && preset.contains("name") && preset.at("name").is_string())
				{
					presets.emplace(preset.at("name").get<std::string>(), preset);
				}
			}
			for (const auto& included : document.value("include", Json::array()))
			{
				if (included.is_string())
				{
					const Macros macros{ .sourceDirectory = root };
					isRead = ReadPresets(file.parent_path() / Expand(included.get<std::string>(), macros), root, read, presets) && isRead;
				}
			}
			return isRead;
		}

		// A cache variable is written as "value" or as { "value": "..." }.
		std::optional<std::string> Text(const Json& object, const char* const key)
		{
			if (!object.is_object() || !object.contains(key))
			{
				return std::nullopt;
			}
			const auto& value = object.at(key);
			if (value.is_string())
			{
				return value.get<std::string>();
			}
			return (value.is_object() && value.contains("value")) ? Text(value, "value") : std::nullopt;
		}

		// What the preset and its parents set; the first to set something wins, even to null.
		struct Collected
		{
			std::map<std::string, Json> variables;
			std::optional<std::string> toolchainFile;
			std::map<std::string, Json> environment;
			std::set<std::string> done;
			std::set<std::string> open; // the chain being followed, to tell a cycle from a shared parent
		};

		// The child wins over its parents, and an earlier parent over a later one.
		bool Apply(const Presets& presets, const std::string& name, Collected& collected)
		{
			const auto found = presets.find(name);
			if ((found == presets.end()) || collected.open.contains(name))
			{
				return false;
			}
			if (!collected.done.insert(name).second)
			{
				return true;
			}
			const auto& preset = found->second;
			if (const auto variables = preset.value("cacheVariables", Json::object()); variables.is_object())
			{
				for (const auto& [key, value] : variables.items()) { collected.variables.emplace(key, value); }
			}
			if (const auto variables = preset.value("environment", Json::object()); variables.is_object())
			{
				for (const auto& [key, value] : variables.items()) { collected.environment.emplace(key, value); }
			}
			if (!collected.toolchainFile)
			{
				collected.toolchainFile = Text(preset, "toolchainFile");
			}
			const auto inherits = preset.value("inherits", Json::array());
			const auto parents = inherits.is_string() ? Json::array({ inherits }) : inherits;
			collected.open.insert(name);
			for (const auto& parent : parents)
			{
				if (!parent.is_string() || !Apply(presets, parent.get<std::string>(), collected))
				{
					return false;
				}
			}
			collected.open.erase(name);
			return true;
		}

		std::optional<std::string> Variable(const Collected& collected, const std::string& name)
		{
			const auto found = collected.variables.find(name);
			if (found == collected.variables.end())
			{
				return std::nullopt;
			}
			return Text(Json{ { "value", found->second } }, "value");
		}
	}

	BuildType ParseBuildType(const std::string_view text)
	{
		const auto isSame = [](const unsigned char a, const unsigned char b) {
			return std::tolower(a) == std::tolower(b);
		};
		for (const auto known : { BuildType::Debug, BuildType::Release, BuildType::RelWithDebInfo, BuildType::MinSizeRel })
		{
			if (std::ranges::equal(text, ToString(known), isSame))
			{
				return known;
			}
		}
		return BuildType::Default;
	}

	std::optional<ResolvedPreset> ResolvePreset(const std::filesystem::path& root, const std::string& name)
	{
		Presets presets;
		std::set<std::filesystem::path> read;
		auto isComplete = true;
		for (const auto* const file : { "CMakePresets.json", "CMakeUserPresets.json" })
		{
			// Either may be absent, but what one includes may not.
			std::error_code error;
			if (std::filesystem::exists(root / file, error))
			{
				isComplete = ReadPresets(root / file, root, read, presets) && isComplete;
			}
		}
		Collected collected;
		if (!Apply(presets, name, collected))
		{
			return std::nullopt;
		}
		const Macros macros{ .sourceDirectory = root, .presetName = name, .environment = &collected.environment };
		// CMake gives `toolchainFile` precedence over the cache variable.
		ResolvedPreset resolved{ .toolchain = collected.toolchainFile ? collected.toolchainFile :
			                                                            Variable(collected, "CMAKE_TOOLCHAIN_FILE"),
			                     .files = { read.begin(), read.end() },
			                     .isComplete = isComplete };
		if (resolved.toolchain)
		{
			resolved.toolchain = Expand(*resolved.toolchain, macros);
		}
		if (const auto written = Variable(collected, "CMAKE_BUILD_TYPE"); written && !written->empty())
		{
			const auto type = Expand(*written, macros);
			resolved.buildType = ParseBuildType(type);
			if (resolved.buildType == BuildType::Default)
			{
				resolved.customBuildType = type;
			}
		}
		return resolved;
	}
}
