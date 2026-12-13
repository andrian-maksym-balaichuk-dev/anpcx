#pragma once

#include <core/Result.h>

#include <cstddef>
#include <functional>
#include <vector>

namespace anpcx
{
	/**
	 * @brief Wall times of the successful runs, in milliseconds.
	 */
	struct BenchmarkStatistics
	{
		double median{ 0 };
		double mean{ 0 };
		double deviation{ 0 }; /**< of the sample */
		double p95{ 0 };       /**< nearest rank */
		double minimum{ 0 };
		double maximum{ 0 };
	};

	/**
	 * @brief What a measurement gave.
	 */
	struct Measurement
	{
		std::vector<double> samples; /**< milliseconds, successful runs only */
		std::size_t failures{ 0 };
	};

	/**
	 * @brief Summarises samples.
	 *
	 * @param samples Milliseconds.
	 * @return The statistics; all zero without samples.
	 */
	[[nodiscard]] BenchmarkStatistics Summarize(std::vector<double> samples);

	/**
	 * @brief Times an action, after warm-up runs that are not counted.
	 *
	 * @param runs Measured runs.
	 * @param warmup Runs before them.
	 * @param prepare Called before every run, outside the timing.
	 * @param action What is measured.
	 * @return The samples; the first error when no run succeeded or preparing failed.
	 */
	[[nodiscard]] Result<Measurement>
	Measure(std::size_t runs, std::size_t warmup, const std::function<Result<>()>& prepare, const std::function<Result<>()>& action);
}
