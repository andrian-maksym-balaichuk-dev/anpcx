#pragma once

#include <config/Manifest.h>
#include <core/Result.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <format>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Reading a provider's own table, `[providers.<id>]`; each provider decides which keys exist.
namespace anpcx
{
	[[nodiscard]] inline std::unexpected<Error> BadSetting(const std::string_view provider, const std::string_view what)
	{
		return Fail(std::format("anpcx.toml: [providers.{}] {}", provider, what));
	}

	/** @brief The keys every component's table takes, beside its own. */
	inline constexpr std::array<std::string_view, 1> CommonSettings{ "env" };

	/** @brief Refuses a key that neither every provider nor this one takes, and lists those it does. */
	[[nodiscard]] inline Result<>
	CheckKeys(const ProviderSettings& settings, const std::string_view provider, const std::span<const std::string_view> own)
	{
		for (const auto& [key, value] : settings.items())
		{
			if (!std::ranges::contains(own, key) && !std::ranges::contains(CommonSettings, key))
			{
				std::string known;
				for (const auto keys : { own, std::span<const std::string_view>{ CommonSettings } })
				{
					for (const auto name : keys) { known.append(known.empty() ? "" : ", ").append(name); }
				}
				return BadSetting(provider, std::format("has no setting '{}'; it takes {}", key, known));
			}
		}
		return {};
	}

	/** @brief A string, or empty without the key. */
	[[nodiscard]] inline Result<std::string>
	SettingText(const ProviderSettings& settings, const std::string_view provider, const std::string& key)
	{
		const auto found = settings.find(key);
		if (found == settings.end())
		{
			return std::string{};
		}
		if (!found->is_string())
		{
			return BadSetting(provider, key + " takes one string");
		}
		return found->get<std::string>();
	}

	/** @brief A string or an array of strings, as a list; empty without the key. */
	[[nodiscard]] inline Result<std::vector<std::string>>
	SettingList(const ProviderSettings& settings, const std::string_view provider, const std::string& key)
	{
		std::vector<std::string> values;
		const auto found = settings.find(key);
		if (found == settings.end())
		{
			return values;
		}
		for (const auto& entry : found->is_array() ? *found : ProviderSettings::array({ *found }))
		{
			if (!entry.is_string())
			{
				return BadSetting(provider, key + " takes strings");
			}
			values.push_back(entry.get<std::string>());
		}
		return values;
	}

	/**
	 * @brief `args`: passed to the tool as written. One that would take over what anpcx itself decides, such as the
	 *        lockfile or the network, is refused before anything runs.
	 */
	[[nodiscard]] inline Result<std::vector<std::string>>
	SettingArguments(const ProviderSettings& settings, const std::string_view provider, const std::span<const std::string_view> reserved)
	{
		ANPCX_TRY(arguments, SettingList(settings, provider, "args"));
		for (const std::string_view argument : arguments)
		{
			const auto name = argument.substr(0, argument.find('='));
			const auto isReserved = std::ranges::any_of(reserved, [&](const std::string_view option) {
				// Both tools accept a long option cut short, so "--lock" is as much the lockfile as "--lockfile".
				return (name == option) || (name.starts_with("--") && (name.size() > 2) && option.starts_with(name)) ||
				    ((option.size() == 2) && argument.starts_with(option));
			});
			if (isReserved)
			{
				return BadSetting(provider, std::format("args: anpcx decides {} itself", name));
			}
		}
		return arguments;
	}

	/** @brief `env`: variables for the tool's process. */
	[[nodiscard]] inline Result<std::map<std::string, std::string>>
	SettingEnvironment(const ProviderSettings& settings, const std::string_view provider, const std::span<const std::string_view> reserved)
	{
		std::map<std::string, std::string> environment;
		const auto found = settings.find("env");
		if (found == settings.end())
		{
			return environment;
		}
		if (!found->is_object())
		{
			return BadSetting(provider, "env is a table of strings");
		}
		for (const auto& [name, value] : found->items())
		{
			if (!value.is_string() || name.contains('=') || std::ranges::contains(reserved, name))
			{
				return BadSetting(provider, "env." + name + " cannot be set");
			}
			environment.emplace(name, value.get<std::string>());
		}
		return environment;
	}
}
