#pragma once

#include <application/SupportService.h>
#include <build/Result.h>

#include <string>

namespace anpcx
{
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
