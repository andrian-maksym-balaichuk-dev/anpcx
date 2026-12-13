#pragma once

#include <core/Result.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief A CMake toolchain file.
	 */
	struct ToolchainFile
	{
		std::filesystem::path path;
		std::string chainloadVariable;        /**< set when it must be told about the user's own toolchain */
		std::vector<std::string> definitions; /**< NAME=value for CMake; the user's own come after and win */
	};

	/**
	 * @brief A CMake preset file that sets a toolchain itself.
	 */
	struct PresetToolchain
	{
		std::string file;                    /**< the preset file that sets toolchains */
		std::vector<std::string> references; /**< the toolchain files it names; empty when unreadable */
	};

	/**
	 * @brief What a CMake toolchain must be composed with.
	 */
	struct ToolchainRequest
	{
		std::filesystem::path user; /**< the user's own toolchain file */
		std::string preset;         /**< empty without one */
		std::vector<PresetToolchain> presets;
		std::vector<std::string> definitions; /**< the user's own, as NAME=value */
	};

	/**
	 * @brief Refuses a preset whose own toolchain would replace a provider's.
	 *
	 * @param request The integration asked for.
	 * @param own File name of the provider's toolchain; a preset naming it is fine.
	 * @param needs What needs it, for the message.
	 * @return An error naming the preset file.
	 */
	[[nodiscard]] inline Result<>
	RejectPresetToolchain(const ToolchainRequest& request, const std::string_view own, const std::string_view needs)
	{
		for (const auto& preset : request.presets)
		{
			const auto isOwn = [&](const std::string& file) { return file.contains(own); };
			if (std::ranges::none_of(preset.references, isOwn))
			{
				return Fail(preset.file + " sets a toolchain and the " + std::string{ needs } + "; pass yours with -DCMAKE_TOOLCHAIN_FILE=<file> so that both apply");
			}
		}
		return {};
	}
}
