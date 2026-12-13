#include <build/systems/cmake/Preset.h>

#include <platform/FileSystem.h>

#include <nlohmann/json.hpp>

#include <map>
#include <set>

namespace anpcx
{
	namespace
	{
		using Json = nlohmann::json;
		using Presets = std::map<std::string, Json>;

		void ReadPresets(const std::filesystem::path& file, std::set<std::filesystem::path>& read, Presets& presets)
		{
			if (!read.insert(file.lexically_normal()).second)
			{
				return;
			}
			const auto document = Json::parse(ReadFile(file).value_or(""), nullptr, false);
			if (!document.is_object())
			{
				return;
			}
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
					ReadPresets(file.parent_path() / included.get<std::string>(), read, presets);
				}
			}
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

	std::optional<ResolvedPreset> ResolvePreset(const std::filesystem::path& root, const std::string& name)
	{
		Presets presets;
		std::set<std::filesystem::path> read;
		for (const auto* const file : { "CMakePresets.json", "CMakeUserPresets.json" })
		{
			ReadPresets(root / file, read, presets);
		}
		Collected collected;
		if (!Apply(presets, name, collected))
		{
			return std::nullopt;
		}
		// CMake gives `toolchainFile` precedence over the cache variable.
		ResolvedPreset resolved{ .toolchain = collected.toolchainFile ? collected.toolchainFile :
			                                                            Variable(collected, "CMAKE_TOOLCHAIN_FILE") };
		if (const auto type = Variable(collected, "CMAKE_BUILD_TYPE"); type && !type->empty())
		{
			for (const auto known : { BuildType::Debug, BuildType::Release, BuildType::RelWithDebInfo, BuildType::MinSizeRel })
			{
				if (*type == ToString(known))
				{
					resolved.buildType = known;
				}
			}
			if (resolved.buildType == BuildType::Default)
			{
				resolved.customBuildType = *type;
			}
		}
		return resolved;
	}
}
