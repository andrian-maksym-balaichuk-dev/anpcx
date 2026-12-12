#pragma once

#include <core/EnumSet.h>
#include <platform/Host.h>
#include <registry/ComponentId.h>

#include <span>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief What every registered component says about itself.
	 */
	template <class ComponentId> struct Descriptor
	{
		ComponentId id;
		std::string_view name;
		std::span<const std::string_view> executables;             /**< external programs it runs */
		std::span<const std::string_view> markers;                 /**< project files that select it */
		EnumSet<HostOS> platforms{ HostOS::Linux, HostOS::MacOS }; /**< hosts it is verified on */
	};
}
