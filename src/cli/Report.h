#pragma once

#include <application/SupportService.h>
#include <build/Result.h>
#include <core/Error.h>

#include <nlohmann/json.hpp>

#include <string>

namespace anpcx
{
	/** @brief The version of every `--json` document; it changes when a key is removed or changes meaning. */
	inline constexpr int JsonSchema{ 1 };

	/**
	 * @brief A `--json` document.
	 *
	 * @param body An object; `schema` is added to it.
	 * @return JSON text.
	 */
	[[nodiscard]] std::string Document(nlohmann::json body);

	/**
	 * @brief A failure as `--json` prints it.
	 *
	 * @param error The failure.
	 * @return JSON text.
	 */
	[[nodiscard]] std::string ToJson(const Error& error);

	/**
	 * @brief One line for `anpcx build`, `run` and `test`.
	 *
	 * @param report The finished build.
	 * @return The line.
	 */
	[[nodiscard]] std::string Summary(const BuildResult& report);

	/**
	 * @brief The report as `--json` prints it.
	 *
	 * @param report The finished build.
	 * @return JSON text.
	 */
	[[nodiscard]] std::string ToJson(const BuildResult& report);

	/**
	 * @brief Prints `anpcx profile build`.
	 *
	 * @param report The finished build.
	 */
	void PrintProfile(const BuildResult& report);
	/**
	 * @brief The support report as `--json` prints it.
	 *
	 * @param report The report.
	 * @return JSON text.
	 */
	[[nodiscard]] std::string ToJson(const SupportReport& report);

	/**
	 * @brief Prints `anpcx support`.
	 *
	 * @param report The report.
	 */
	void PrintSupport(const SupportReport& report);
}
