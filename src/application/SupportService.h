#pragma once

#include <application/Components.h>
#include <registry/Descriptor.h>

#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief Whether a component's tool can be used on this machine.
	 */
	enum class Availability : std::uint8_t
	{
		Available,
		Missing,
		Incompatible /**< a program of that name exists and is something else */
	};

	/**
	 * @brief One registered component and what it supports.
	 */
	struct ComponentSupport
	{
		std::string_view id;
		std::string_view name;
		Availability availability{ Availability::Missing };
		HostSupport support;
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
		std::vector<ComponentSupport> compilers;
		std::vector<ComponentSupport> tools;
	};

	/**
	 * @brief Describes the registry and probes which tools are installed.
	 *
	 * @param components The registry.
	 * @return The report.
	 */
	[[nodiscard]] SupportReport DescribeSupport(const Components& components);
}
