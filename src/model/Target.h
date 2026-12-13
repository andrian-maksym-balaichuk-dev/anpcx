#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief What a target of anpcx.toml builds.
	 */
	enum class TargetType : std::uint8_t
	{
		Executable,
		Static,
		Shared,
		Object,
		Interface /**< compiles nothing; only hands its usage requirements on */
	};

	/**
	 * @brief What compiling and linking needs, for one visibility.
	 */
	struct Usage
	{
		std::vector<std::string> include; /**< relative to the project */
		std::vector<std::string> defines;
		std::vector<std::string> compileOptions;
		std::vector<std::string> linkOptions;
		std::vector<std::string> link; /**< targets, aliases or dependencies */
	};

	/**
	 * @brief One `[target.<name>]`. The build backend propagates the usage requirements.
	 */
	struct Target
	{
		std::string name;
		TargetType type{ TargetType::Executable };
		bool isTest{ false };             /**< an executable that `anpcx test` runs */
		std::vector<std::string> sources; /**< files and directories, relative to the project */
		std::vector<std::string> aliases;
		Usage own;       /**< this target only */
		Usage exported;  /**< this target and whatever links it */
		Usage consumers; /**< only what links it */
	};
}
