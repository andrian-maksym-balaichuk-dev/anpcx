#pragma once

#include <application/Components.h>
#include <platform/Host.h>

#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief One registered component and what it supports.
	 */
	struct ComponentSupport
	{
		std::string_view id;
		std::string_view name;
		bool isAvailable{ false }; /**< its tool was found on this machine */
		EnumSet<HostOS> verifiedOn;
		std::vector<std::string_view> features;  /**< implemented operations and declared traits */
		std::vector<std::string_view> worksWith; /**< systems of a provider, generators of a system */
	};

	/**
	 * @brief Every registered component, by family.
	 */
	struct SupportReport
	{
		std::vector<ComponentSupport> providers;
		std::vector<ComponentSupport> systems;
		std::vector<ComponentSupport> generators;
		std::vector<ComponentSupport> caches;
	};

	/**
	 * @brief Describes the registry and probes which tools are installed.
	 *
	 * @param components The registry.
	 * @return The report.
	 */
	[[nodiscard]] SupportReport DescribeSupport(const Components& components);
}
