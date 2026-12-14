#include <application/SelfService.h>
#include <cli/Commands.h>
#include <cli/Report.h>
#include <platform/Host.h>
#include <platform/Process.h>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <print>

// A failed print may terminate the app.
int main(int argc, char** argv) // NOLINT(bugprone-exception-escape)
{
	using namespace anpcx;
	auto isJson = false;
	// Where the failure is reported: a program that asked for JSON reads stdout.
	const auto report = [&](const Error& error) {
		if (isJson)
		{
			std::println("{}", ToJson(error));
		}
		else
		{
			std::println(stderr, "anpcx: error: {}", error.message);
		}
		return static_cast<int>(error.kind);
	};
	try
	{
		// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the C entry point
		const std::vector<std::string> arguments{ argv + 1, argv + argc };
		if (CurrentHost() == HostOS::Windows)
		{
			std::error_code error;
			const auto self = std::filesystem::canonical(Which(*argv).value_or(*argv), error);
			if (const auto code = error ? std::nullopt : HandOver(self, arguments))
			{
				return *code;
			}
		}
		auto result = ParseOptions(arguments).and_then([&](Options options) {
			options.program = *argv; // to measure its own start
			isJson = options.format == OutputFormat::Json;
			return RunCommand(std::move(options));
		}).or_else([&](const Error& error) -> Result<int> {
			// A command line that did not parse can still have asked for JSON.
			const auto ours = std::ranges::find(arguments, "--");
			isJson = isJson || (std::ranges::find(arguments.begin(), ours, "--json") != ours);
			return report(error);
		});
		return *result;
	}
	catch (const std::exception& error) // filesystem and JSON errors on malformed input
	{
		return report({ .message = error.what() });
	}
}
