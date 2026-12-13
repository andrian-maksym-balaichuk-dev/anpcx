#pragma once

#include <cli/Options.h>

namespace anpcx
{
	/**
	 * @brief `anpcx bench`.
	 *
	 * @param options The command line.
	 * @return The exit code.
	 */
	[[nodiscard]] Result<int> BenchCommand(const Options& options);

	/**
	 * @brief `anpcx optimize`.
	 *
	 * @param options The command line.
	 * @return The exit code.
	 */
	[[nodiscard]] Result<int> OptimizeCommand(const Options& options);

	/**
	 * @brief `anpcx self`.
	 *
	 * @param options The command line.
	 * @return The exit code.
	 */
	[[nodiscard]] Result<int> SelfCommand(const Options& options);

	/**
	 * @brief `anpcx toolchain`.
	 *
	 * @param options The command line.
	 * @return The exit code.
	 */
	[[nodiscard]] Result<int> ToolchainCommand(const Options& options);
}
