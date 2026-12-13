#pragma once

#include <package/Requirement.h>

#include <array>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief Two requirements of one package that Conan cannot both satisfy.
	 */
	struct Conflict
	{
		struct Side
		{
			std::string by;    /**< "name/version" of the package that asks; empty for the project itself */
			std::string wants; /**< what it asks for, as "name/version" */
		};

		std::string package;
		std::array<Side, 2> sides;
	};

	/**
	 * @brief Requirements as they are asked for after conflicts.
	 */
	struct Relaxation
	{
		std::vector<Requirement> packages;
		std::set<std::string> moved;
		std::set<std::string> narrowed;
		bool mayHoldBack{ true }; /**< whether an older release may be asked for */
	};

	/**
	 * @brief Reads the conflict that `conan graph info --format=json` reports.
	 *
	 * @param graph Its output.
	 * @return The conflict; nothing for another failure.
	 */
	[[nodiscard]] std::optional<Conflict> ParseConflict(std::string_view graph);

	/**
	 * @brief Asks differently without changing what was asked. A range moves behind the others, where Conan accepts the
	 *        version they need. Failing that, a package without any constraint is held below the version that clashed.
	 *
	 * @param relaxation What to change.
	 * @param conflict What Conan reported.
	 * @return What was done; nothing when there is nothing left to try.
	 */
	[[nodiscard]] std::optional<std::string> Relax(Relaxation& relaxation, const Conflict& conflict);

	/**
	 * @brief Says who wants what, and what to ask for instead.
	 *
	 * @param conflict The conflict.
	 * @param declared What the user asked for.
	 * @return The message.
	 */
	[[nodiscard]] std::string Explain(const Conflict& conflict, const std::vector<Requirement>& declared);
}
