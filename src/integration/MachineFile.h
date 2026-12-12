#pragma once

#include <cstdint>
#include <filesystem>

namespace anpcx
{
	/**
	 * @brief Which Meson option takes a machine file.
	 */
	enum class MachineKind : std::uint8_t
	{
		Native,
		Cross
	};

	/**
	 * @brief A Meson machine file.
	 */
	struct MachineFile
	{
		std::filesystem::path path;
		MachineKind kind{ MachineKind::Native };
	};
}
