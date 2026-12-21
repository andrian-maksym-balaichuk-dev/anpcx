#pragma once

#include <application/Components.h>
#include <config/Manifest.h>
#include <platform/Process.h>

#include <optional>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief A component whose program `anpcx <id> ...` runs.
	 */
	struct ComponentTool
	{
		std::string_view id;
		std::string_view category; /**< its section in anpcx.toml */
		std::string_view executable;
	};

	/**
	 * @brief Every component that has a program, in registry order.
	 *
	 * @param components The registry.
	 * @return Their names and programs.
	 */
	[[nodiscard]] inline std::vector<ComponentTool> Tools(const Components& components)
	{
		std::vector<ComponentTool> tools;
		const auto add = [&](const auto& entries, const std::string_view category) {
			for (const auto& entry : entries)
			{
				if (!entry.descriptor.executables.empty())
				{
					tools.push_back({ entry.descriptor.id.value, category, entry.descriptor.executables.front() });
				}
			}
		};
		add(components.providers, "providers");
		add(components.systems, ToolCategories[0]);
		// Of several names for one program, the one that is installed.
		for (const auto& entry : components.systems)
		{
			if (!entry.descriptor.traits.Has(SystemTrait::AnyExecutable))
			{
				continue;
			}
			const auto found = std::ranges::find_if(entry.descriptor.executables, [](const std::string_view program) {
				return Which(program).has_value();
			});
			if (found != entry.descriptor.executables.end())
			{
				std::ranges::find(tools, entry.descriptor.id.value, &ComponentTool::id)->executable = *found;
			}
		}
		add(components.generators, ToolCategories[1]);
		add(components.caches, ToolCategories[2]);
		add(components.compilers, ToolCategories[3]);
		add(components.tools, ToolCategories[4]);
		return tools;
	}

	/** @brief The tool of that name, if any. */
	[[nodiscard]] inline std::optional<ComponentTool> FindTool(const Components& components, const std::string_view id)
	{
		for (const auto& tool : Tools(components))
		{
			if (tool.id == id)
			{
				return tool;
			}
		}
		return std::nullopt;
	}
}
