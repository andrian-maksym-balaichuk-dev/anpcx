#pragma once

#include <registry/Descriptor.h>

#include <concepts>
#include <span>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief One registered tool: a program anpcx runs for `anpcx <id> ...` and nothing else.
	 */
	struct ToolEntry
	{
		Descriptor<ToolId> descriptor;
		std::string_view database; /**< the argument that names the last build's compile database; empty when it takes none */
		std::string_view program;  /**< the argument before the program to debug; empty when it takes none */
		bool isRunInRoot{ false }; /**< it reads a file of the project's root when none is named */
	};

	/**
	 * @brief What a type needs to be registered as a tool.
	 */
	template <class T>
	concept Tool = requires {
		{ T::Entry() } -> std::same_as<ToolEntry>;
	};

	/**
	 * @brief Makes the registry entry of a tool.
	 *
	 * @return The entry.
	 */
	template <Tool T> [[nodiscard]] consteval ToolEntry RegisterTool()
	{
		return T::Entry();
	}

	inline constexpr HostSupport AnyHost{ .linuxHost = SupportLevel::Delegated,
		                                  .macOS = SupportLevel::Delegated,
		                                  .windows = SupportLevel::Delegated };
	inline constexpr HostSupport MacOSOnly{ .macOS = SupportLevel::Delegated };
	inline constexpr HostSupport WindowsOnly{ .windows = SupportLevel::Delegated };

	/**
	 * @brief The entry of a tool that has nothing but its program.
	 *
	 * @param id What `anpcx <id>` and `[tools.<id>]` call it.
	 * @param name For messages.
	 * @param executables The program.
	 * @param support Where it exists.
	 * @return The entry.
	 */
	[[nodiscard]] constexpr ToolEntry
	DescribeTool(const std::string_view id, const std::string_view name, const std::span<const std::string_view> executables, const HostSupport support)
	{
		ToolEntry entry;
		entry.descriptor.id = { id };
		entry.descriptor.name = name;
		entry.descriptor.executables = executables;
		entry.descriptor.support = support;
		return entry;
	}
}
