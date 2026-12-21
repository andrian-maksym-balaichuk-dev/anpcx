#pragma once

#include <algorithm>
#include <filesystem>
#include <platform/FileSystem.h>
#include <span>
#include <string>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief Whether every entry is named.
	 *
	 * @param entries Registry entries.
	 * @return True when no identifier is empty.
	 */
	template <class Entries> [[nodiscard]] consteval bool HasIds(const Entries& entries)
	{
		return std::ranges::none_of(entries, [](const auto& entry) { return entry.descriptor.id.value.empty(); });
	}

	/**
	 * @brief Whether every generator a build system binds is registered.
	 *
	 * @param systems Build system entries.
	 * @param generators Generator entries.
	 * @return True when each binding has its entry.
	 */
	template <class Systems, class Generators>
	[[nodiscard]] consteval bool HasKnownGenerators(const Systems& systems, const Generators& generators)
	{
		return std::ranges::all_of(systems, [&](const auto& system) {
			return std::ranges::all_of(system.descriptor.generators, [&](const auto& binding) {
				return std::ranges::any_of(generators, [&](const auto& entry) {
					return entry.descriptor.id == binding.id;
				});
			});
		});
	}

	/**
	 * @brief Looks a component up by the identifier a user typed.
	 *
	 * @param entries Registered components of one kind.
	 * @param id The identifier.
	 * @return The entry, or null.
	 */
	template <class Entry> [[nodiscard]] const Entry* FindById(const std::span<const Entry> entries, const std::string_view id)
	{
		const auto found =
		    std::ranges::find_if(entries, [&](const Entry& entry) { return entry.descriptor.id.value == id; });
		return (found == entries.end()) ? nullptr : &*found;
	}

	/**
	 * @brief Lists identifiers for a message, as "conan or vcpkg".
	 *
	 * @param entries Registered components of one kind.
	 * @param filter Which of them to name.
	 * @return The list.
	 */
	template <class Entry, class Filter>
	[[nodiscard]] std::string Choices(const std::span<const Entry> entries, const Filter filter)
	{
		std::string text;
		for (const auto& entry : entries)
		{
			if (filter(entry))
			{
				text += text.empty() ? "" : " or ";
				text += entry.descriptor.id.value;
			}
		}
		return text;
	}

	/**
	 * @brief Asks whether a directory holds one of the files that select a component.
	 *
	 * @param root Directory to look in.
	 * @param markers File names.
	 * @return Whether one exists.
	 */
	[[nodiscard]] inline bool HasMarker(const std::filesystem::path& root, const std::span<const std::string_view> markers)
	{
		return std::ranges::any_of(markers, [&](const std::string_view file) { return HasFile(root, file); });
	}

	/**
	 * @brief Whether no tool is called like another component: `anpcx <name>` would only reach one of them.
	 *
	 * @param tools Tool entries.
	 * @param others Entries of every other kind.
	 * @return True when no name is shared.
	 */
	template <class Tools, class... Others>
	[[nodiscard]] consteval bool HasOwnNames(const Tools& tools, const Others&... others)
	{
		return std::ranges::all_of(tools, [&](const auto& tool) {
			const auto isOther = [&](const auto& entry) { return entry.descriptor.id.value == tool.descriptor.id.value; };
			return (std::ranges::none_of(others, isOther) && ...);
		});
	}

	/**
	 * @brief Checks at compile time that no identifier is registered twice.
	 *
	 * @param entries Registered components of one kind.
	 * @return Whether all identifiers differ.
	 */
	template <class Entries> [[nodiscard]] consteval bool HasUniqueIds(const Entries& entries)
	{
		return std::ranges::all_of(entries, [&](const auto& one) {
			return std::ranges::count_if(entries, [&](const auto& other) {
				       return other.descriptor.id == one.descriptor.id;
			       }) == 1;
		});
	}
}
