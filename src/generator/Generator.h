#pragma once

#include <generator/Descriptor.h>
#include <model/Configuration.h>
#include <model/Step.h>

#include <concepts>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief A run of the generated build.
	 */
	struct ExecuteRequest
	{
		std::string program;
		std::filesystem::path directory;
		Jobs jobs{ Jobs::Automatic };
		std::string target;        /**< empty for the default */
		std::string configuration; /**< only for multi-configuration generators */
	};

	/**
	 * @brief One registered generator, and how to run what it generates.
	 */
	struct GeneratorEntry
	{
		GeneratorDescriptor descriptor;
		std::string_view log; /**< file in the build directory that records steps; may be empty */
		/**
		 * @brief The command that runs the build directly; null when the build system must do it.
		 *
		 * @param request What to run.
		 * @return The argument vector.
		 */
		std::vector<std::string> (*command)(const ExecuteRequest& request){ nullptr };
		/**
		 * @brief Reads the steps of the last build from the log; null without one.
		 *
		 * @param before The log before it.
		 * @param after The log after it.
		 * @return The new steps.
		 */
		std::vector<Step> (*steps)(std::string_view before, std::string_view after){ nullptr };
	};

	/**
	 * @brief What a type needs to be registered as a generator.
	 */
	template <class T>
	concept Generator = requires {
		{ T::Descriptor() } -> std::same_as<GeneratorDescriptor>;
	};

	/**
	 * @brief Makes the registry entry of a generator; its optional members set what it can do.
	 *
	 * @return The entry.
	 */
	template <Generator T> [[nodiscard]] consteval GeneratorEntry RegisterGenerator()
	{
		GeneratorEntry entry{ .descriptor = T::Descriptor() };
		if constexpr (requires { &T::Command; })
		{
			entry.command = &T::Command;
		}
		if constexpr (requires { &T::Steps; })
		{
			entry.log = T::Log;
			entry.steps = &T::Steps;
		}
		return entry;
	}
}
