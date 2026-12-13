// Windows cannot start a shell script. A copy of this, named after one, hands it to sh.
#include <platform/Process.h>

#include <cstdlib>
#include <filesystem>
#include <string>
#include <vector>

int main(const int argc, const char* const* argv)
{
	char* program = nullptr;
	_get_pgmptr(&program);
	std::vector<std::string> arguments{ ANPCX_SH, std::filesystem::path{ program }.replace_extension().string() };
	arguments.insert(arguments.end(), argv + 1, argv + argc);
	return anpcx::Run({ .arguments = arguments }).value_or(127);
}
