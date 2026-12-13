#include <application/BenchmarkService.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <numeric>
#include <optional>

namespace anpcx
{
	BenchmarkStatistics Summarize(std::vector<double> samples)
	{
		if (samples.empty())
		{
			return {};
		}
		std::ranges::sort(samples);
		const auto count = samples.size();
		const auto mean = std::accumulate(samples.begin(), samples.end(), 0.0) / static_cast<double>(count);
		auto squares = 0.0;
		for (const auto sample : samples) { squares += (sample - mean) * (sample - mean); }
		const auto rank = static_cast<std::size_t>(std::ceil(0.95 * static_cast<double>(count)));
		return { .median = (samples[(count - 1) / 2] + samples[count / 2]) / 2,
			     .mean = mean,
			     .deviation = (count > 1) ? std::sqrt(squares / static_cast<double>(count - 1)) : 0.0,
			     .p95 = samples[rank - 1],
			     .minimum = samples.front(),
			     .maximum = samples.back() };
	}

	Result<Measurement>
	Measure(const std::size_t runs, const std::size_t warmup, const std::function<Result<>()>& prepare, const std::function<Result<>()>& action)
	{
		Measurement measurement;
		std::optional<Error> first;
		for (std::size_t i = 0; i < warmup + runs; ++i)
		{
			ANPCX_CHECK(prepare());
			const auto start = std::chrono::steady_clock::now();
			const auto result = action();
			const std::chrono::duration<double, std::milli> time = std::chrono::steady_clock::now() - start;
			if (i < warmup)
			{
				continue;
			}
			if (result)
			{
				measurement.samples.push_back(time.count());
			}
			else
			{
				first = first ? first : result.error();
				++measurement.failures;
			}
		}
		if (measurement.samples.empty() && first)
		{
			return std::unexpected{ *first };
		}
		return measurement;
	}
}
