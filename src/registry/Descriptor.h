#pragma once

#include <core/EnumSet.h>
#include <registry/ComponentId.h>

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
	 * @brief What every registered component says about itself.
	 */
	template <class ComponentId> struct Descriptor
	{
		ComponentId id;
		std::string_view name;
		std::span<const std::string_view> executables; /**< external programs it runs */
		std::span<const std::string_view> markers;     /**< project files that select it */
		HostSupport support;
	};
}
