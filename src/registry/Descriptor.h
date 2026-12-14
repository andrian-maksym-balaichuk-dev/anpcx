#pragma once

#include <core/EnumSet.h>
#include <platform/Host.h>
#include <registry/ComponentId.h>

#include <cassert>
#include <cstdint>
#include <span>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief How much of a component works on a host.
	 */
	enum class SupportLevel : std::uint8_t
	{
		Unsupported,
		Delegated, /**< passed on to another tool */
		Partial,
		Full
	};

	/**
	 * @brief The support a component claims; nothing is claimed unless it says so.
	 */
	struct HostSupport
	{
		SupportLevel linuxHost{ SupportLevel::Unsupported };
		SupportLevel macOS{ SupportLevel::Unsupported };
		SupportLevel windows{ SupportLevel::Unsupported };
	};

	/**
	 * @brief Picks the support on one host.
	 *
	 * @param host The host.
	 * @param support The support on every host.
	 * @return Its level there.
	 */
	[[nodiscard]] constexpr SupportLevel SupportOn(const HostOS host, const HostSupport& support)
	{
		switch (host)
		{
		case HostOS::Linux: return support.linuxHost;
		case HostOS::MacOS: return support.macOS;
		case HostOS::Windows: return support.windows;
		default: assert(false); return SupportLevel::Unsupported;
		}
	}

	/**
	 * @brief What every registered component says about itself.
	 */
	template <class ComponentId> struct Descriptor
	{
		ComponentId id;
		std::string_view name;
		std::span<const std::string_view> executables; /**< external programs it runs */
		std::span<const std::string_view> markers;     /**< project files that select it */
		std::span<const std::string_view> settings;    /**< keys of its anpcx.toml table; `env` is every component's */
		HostSupport support;
	};
}
