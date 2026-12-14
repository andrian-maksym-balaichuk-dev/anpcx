#pragma once

#include <generator/Generator.h>
#include <model/Step.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Ninja, run directly: going through `cmake --build` adds a process to every no-op build.
	 */
	struct NinjaGenerator
	{
		static constexpr std::string_view Log{ ".ninja_log" };

		/**
		 * @copydoc GeneratorEntry::descriptor
		 */
		[[nodiscard]] static consteval GeneratorDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "ninja" };
			GeneratorDescriptor descriptor;
			descriptor.id = { "ninja" };
			descriptor.name = "Ninja";
			descriptor.support = { .linuxHost = SupportLevel::Full, .macOS = SupportLevel::Full, .windows = SupportLevel::Partial };
			descriptor.executables = Executables;
			static constexpr std::array<std::string_view, 1> Settings{ "strict-headers" };
			descriptor.settings = Settings;
			descriptor.dependencyLog = ".ninja_deps";
			descriptor.traits = { GeneratorTrait::ParallelByDefault };
			return descriptor;
		}
		/**
		 * @copydoc GeneratorEntry::command
		 */
		[[nodiscard]] static std::vector<std::string> Command(const ExecuteRequest& request);
		/**
		 * @copydoc GeneratorEntry::steps
		 */
		[[nodiscard]] static std::vector<Step> Steps(std::string_view before, std::string_view after);
	};

	/**
	 * @brief Ninja Multi-Config, run directly on the build file of one configuration.
	 */
	struct NinjaMultiGenerator
	{
		static constexpr std::string_view Log{ ".ninja_log" };

		/**
		 * @copydoc GeneratorEntry::descriptor
		 */
		[[nodiscard]] static consteval GeneratorDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "ninja" };
			GeneratorDescriptor descriptor;
			descriptor.id = { "ninja-multi" };
			descriptor.name = "Ninja Multi-Config";
			descriptor.support = { .linuxHost = SupportLevel::Delegated, .macOS = SupportLevel::Delegated, .windows = SupportLevel::Delegated };
			descriptor.executables = Executables;
			static constexpr std::array<std::string_view, 1> Settings{ "strict-headers" };
			descriptor.settings = Settings;
			descriptor.dependencyLog = ".ninja_deps";
			descriptor.traits = { GeneratorTrait::ParallelByDefault, GeneratorTrait::MultiConfiguration };
			return descriptor;
		}
		/**
		 * @copydoc GeneratorEntry::command
		 */
		[[nodiscard]] static std::vector<std::string> Command(const ExecuteRequest& request);
		/**
		 * @copydoc GeneratorEntry::steps
		 */
		[[nodiscard]] static std::vector<Step> Steps(std::string_view before, std::string_view after);
	};
}
