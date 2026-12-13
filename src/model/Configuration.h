#pragma once

#include <cassert>
#include <cstdint>
#include <optional>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief The build type asked for. `Default` leaves it to the kind of project.
	 */
	enum class BuildType : std::uint8_t
	{
		Default,
		Debug,
		Release,
		RelWithDebInfo,
		MinSizeRel
	};

	/**
	 * @brief Parallel jobs; any value other than `Automatic` is the number itself.
	 */
	// NOLINTNEXTLINE(performance-enum-size): a job count can exceed what a byte holds
	enum class Jobs : std::uint32_t
	{
		Automatic = 0
	};

	/**
	 * @brief What is built, and how hard.
	 */
	struct BuildConfiguration
	{
		BuildType buildType{ BuildType::Default };
		bool isTypeInferred{ false }; /**< anpcx chose the type; nobody asked for it */
		Jobs jobs{ Jobs::Automatic };
	};

	/**
	 * @brief Names a build type as tools spell it.
	 *
	 * @param type The build type.
	 * @return The name; empty for `Default`.
	 */
	[[nodiscard]] constexpr std::string_view ToString(const BuildType type)
	{
		switch (type)
		{
		case BuildType::Default: return "";
		case BuildType::Debug: return "Debug";
		case BuildType::Release: return "Release";
		case BuildType::RelWithDebInfo: return "RelWithDebInfo";
		case BuildType::MinSizeRel: return "MinSizeRel";
		default: assert(false); return "";
		}
	}

	/**
	 * @brief The C++ standards anpcx.toml accepts.
	 */
	enum class CppStandard : std::uint8_t
	{
		Unspecified = 0, /**< left to the package provider */
		Cpp11 = 11,
		Cpp14 = 14,
		Cpp17 = 17,
		Cpp20 = 20,
		Cpp23 = 23,
		Cpp26 = 26
	};

	/**
	 * @brief The language of the sources that consume the dependencies.
	 */
	enum class Language : std::uint8_t
	{
		C,
		Cxx
	};

	/**
	 * @brief How far anpcx may go to make the dependencies it was given fit together.
	 */
	enum class ResolutionMode : std::uint8_t
	{
		Unspecified, /**< what anpcx.toml says, else `Compatible` */
		Compatible,  /**< may take an older release of a package that has no version */
		Newest,      /**< never holds a package back; a clash is reported */
		Exact        /**< every dependency must have an exact version */
	};

	/**
	 * @brief Reads "compatible", "newest" or "exact".
	 *
	 * @param text What the user wrote.
	 * @return The mode; nothing for another word.
	 */
	[[nodiscard]] constexpr std::optional<ResolutionMode> ParseResolutionMode(const std::string_view text)
	{
		if (text == "compatible")
		{
			return ResolutionMode::Compatible;
		}
		if (text == "newest")
		{
			return ResolutionMode::Newest;
		}
		if (text == "exact")
		{
			return ResolutionMode::Exact;
		}
		return std::nullopt;
	}

	/**
	 * @brief Whether a compiler cache is added to the build.
	 */
	enum class CachePolicy : std::uint8_t
	{
		Use,
		Disabled
	};
}
