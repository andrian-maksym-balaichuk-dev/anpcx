#include <cli/Commands.h>

#include <cstdio>
#include <exception>
#include <print>

// A failed print may terminate the app.
int main(int argc, char** argv) // NOLINT(bugprone-exception-escape)
{
	using namespace anpcx;
	try
	{
		// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): the C entry point
		const std::vector<std::string> arguments{ argv + 1, argv + argc };
		auto result = ParseOptions(arguments).and_then([&](Options options) {
			options.program = *argv; // to measure its own start
			return RunCommand(std::move(options));
		});
		if (result)
		{
			return *result;
		}
		std::println(stderr, "anpcx: error: {}", result.error().message);
		return static_cast<int>(result.error().kind);
	}
	catch (const std::exception& error) // filesystem and JSON errors on malformed input
	{
		std::println(stderr, "anpcx: error: {}", error.what());
		return static_cast<int>(ErrorKind::Environment);
	}
}
