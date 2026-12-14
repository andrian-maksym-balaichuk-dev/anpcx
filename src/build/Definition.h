#pragma once

#include <build/Request.h>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief Reads what `-D` gives a variable or option of the build system.
	 *
	 * @param options What the user asked for.
	 * @param name The variable.
	 * @return The value of the last definition, written as NAME=value or NAME:TYPE=value; empty without one.
	 */
	[[nodiscard]] std::optional<std::string> DefinedValue(const BuildOptions& options, std::string_view name);

	/** @brief In strict mode, make the generator rediscover dependencies and caches preprocess again. */
	[[nodiscard]] Result<>
	CheckHeaders(const BuildRequest& request, const GeneratorEntry* generator, const std::filesystem::path& directory, Environment& environment);

	/** @brief In every managed build directory: the identity of the environment it was made in. */
	inline constexpr std::string_view EnvironmentRecord{ "anpcx-environment" };

	/**
	 * @brief Where an environment's dependency files go.
	 *
	 * @param state The project's state directory.
	 * @param environment `BuildOptions::environment`.
	 * @return The state directory itself for the first environment, else one of its own below it.
	 */
	[[nodiscard]] inline std::filesystem::path EnvironmentState(const std::filesystem::path& state, const std::string& environment)
	{
		return environment.empty() ? state : state / ("env" + environment);
	}

	/**
	 * @brief Records a build type the user gave as a definition, where it beats a preset, and what is wrong with it.
	 *
	 * @param needs Receives the type.
	 * @param options What the user asked for.
	 * @param definition The definition, for messages.
	 * @param type What it means; `Default` when no build type matches it.
	 */
	void DeclareBuildType(PackageNeeds& needs, const BuildOptions& options, const std::string& definition, BuildType type);
}
