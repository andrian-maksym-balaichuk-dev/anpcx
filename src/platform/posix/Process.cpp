#include <platform/Process.h>

#include <array>
#include <cerrno>
#include <cstdlib>
#include <fcntl.h>
#include <fstream>
#include <spawn.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <system_error>
#include <unistd.h>

extern char** environ; // NOLINT(readability-redundant-declaration): not declared by any macOS header

namespace anpcx
{
	namespace
	{
		constexpr int SignalExitBase{ 128 };
		constexpr std::size_t PipeChunkBytes{ 4096 };

		// posix_spawn takes mutable pointers, so they point into `strings`.
		std::vector<char*> ToPointers(std::vector<std::string>& strings)
		{
			std::vector<char*> pointers;
			pointers.reserve(strings.size() + 1);
			for (auto& text : strings) { pointers.push_back(text.data()); }
			pointers.push_back(nullptr);
			return pointers;
		}

		std::vector<std::string> MergeEnvironment(const Environment& added)
		{
			std::vector<std::string> variables;
			// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): environ is a C array
			for (char** entry = environ; *entry != nullptr; ++entry)
			{
				const std::string_view variable{ *entry };
				if (!added.contains(std::string{ variable.substr(0, variable.find('=')) }))
				{
					variables.emplace_back(variable);
				}
			}
			for (const auto& [name, value] : added)
			{
				auto& variable = variables.emplace_back(name);
				variable += '=';
				variable += value;
			}
			return variables;
		}

		void ReadAll(const int descriptor, std::string& output)
		{
			std::array<char, PipeChunkBytes> buffer{};
			while (true)
			{
				const auto count = read(descriptor, buffer.data(), buffer.size());
				if (count > 0)
				{
					output.append(buffer.data(), static_cast<std::size_t>(count));
				}
				else if ((count == 0) || (errno != EINTR))
				{
					return;
				}
			}
		}

		Result<int> Wait(const pid_t process)
		{
			auto status = 0;
			while (waitpid(process, &status, 0) < 0)
			{
				if (errno != EINTR)
				{
					return Fail("waitpid failed");
				}
			}
			// NOLINTNEXTLINE(cppcoreguidelines-pro-type-cstyle-cast,readability-*): POSIX status macros
			return WIFEXITED(status) ? WEXITSTATUS(status) : SignalExitBase + WTERMSIG(status);
		}
	}

	Result<int> Run(const Command& command)
	{
		if (const auto log = GetEnvironment("ANPCX_SPAWN_LOG"); !log.empty()) // benchmarks count processes
		{
			std::ofstream{ log, std::ios::app } << command.arguments.front() << '\n';
		}
		auto arguments = command.arguments;
		// Nothing to add: the child inherits `environ` as it is, with no copy.
		auto variables = command.environment.empty() ? std::vector<std::string>{} : MergeEnvironment(command.environment);
		const auto argumentPointers = ToPointers(arguments);
		const auto variablePointers = ToPointers(variables);

		std::array<int, 2> pipeEnds{ -1, -1 };
		posix_spawn_file_actions_t actions{};
		posix_spawn_file_actions_init(&actions);
		if (command.capture != nullptr)
		{
			if (pipe(pipeEnds.data()) != 0)
			{
				posix_spawn_file_actions_destroy(&actions);
				return Fail("pipe failed");
			}
			posix_spawn_file_actions_adddup2(&actions, pipeEnds[1], STDOUT_FILENO);
			if (command.areErrorsCaptured)
			{
				posix_spawn_file_actions_adddup2(&actions, pipeEnds[1], STDERR_FILENO);
			}
			posix_spawn_file_actions_addclose(&actions, pipeEnds[0]);
			posix_spawn_file_actions_addclose(&actions, pipeEnds[1]);
		}
		else if (command.output == OutputRouting::Stderr)
		{
			posix_spawn_file_actions_adddup2(&actions, STDERR_FILENO, STDOUT_FILENO);
		}
		if (!command.input.empty())
		{
			posix_spawn_file_actions_addopen(&actions, STDIN_FILENO, command.input.c_str(), O_RDONLY, 0);
		}
		if (!command.directory.empty())
		{
// Deprecated by macOS 26 for a name that older systems lack.
#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
#endif
			posix_spawn_file_actions_addchdir_np(&actions, command.directory.c_str());
#ifdef __clang__
#pragma clang diagnostic pop
#endif
		}
		pid_t process{ 0 };
		const auto status = posix_spawnp(
		    &process, argumentPointers.front(), &actions, nullptr, argumentPointers.data(),
		    command.environment.empty() ? environ : variablePointers.data());
		posix_spawn_file_actions_destroy(&actions);
		if (command.capture != nullptr)
		{
			close(pipeEnds[1]);
		}
		if ((status == 0) && (command.capture != nullptr))
		{
			ReadAll(pipeEnds[0], *command.capture);
		}
		if (command.capture != nullptr)
		{
			close(pipeEnds[0]);
		}
		if (status != 0)
		{
			return Fail(
			    "cannot run '" + command.arguments.front() + "': " + std::error_code{ status, std::generic_category() }.message());
		}
		return Wait(process);
	}

	long PhysicalMemoryKib()
	{
		const auto pages = sysconf(_SC_PHYS_PAGES);
		const auto size = sysconf(_SC_PAGE_SIZE);
		constexpr long BytesPerKib{ 1024 };
		return ((pages > 0) && (size > 0)) ? pages * (size / BytesPerKib) : 0;
	}

	Environment EnvironmentWithPrefix(const std::string_view prefix)
	{
		Environment found;
		// NOLINTNEXTLINE(cppcoreguidelines-pro-bounds-pointer-arithmetic): environ is a C array
		for (char** entry = environ; *entry != nullptr; ++entry)
		{
			const std::string_view variable{ *entry };
			const auto equals = variable.find('=');
			if (variable.starts_with(prefix) && (equals != std::string_view::npos))
			{
				found.emplace(variable.substr(0, equals), variable.substr(equals + 1));
			}
		}
		return found;
	}

	std::string GetEnvironment(const std::string& name)
	{
		const auto* const value = std::getenv(name.c_str()); // NOLINT(concurrency-mt-unsafe): anpcx has one thread
		return (value != nullptr) ? value : "";
	}

	void SetEnvironment(const std::string& name, const std::string& value)
	{
		setenv(name.c_str(), value.c_str(), 1); // NOLINT(concurrency-mt-unsafe): anpcx has one thread
	}

	std::optional<std::filesystem::path> Which(const std::string_view program)
	{
		const auto isExecutable = [](const std::filesystem::path& file) {
			std::error_code error;
			return (access(file.c_str(), X_OK) == 0) && std::filesystem::is_regular_file(file, error);
		};
		if (program.contains('/'))
		{
			std::filesystem::path file{ program };
			return isExecutable(file) ? std::optional{ std::move(file) } : std::nullopt;
		}
		const auto path = GetEnvironment("PATH");
		for (auto start = std::size_t{ 0 }; start <= path.size();)
		{
			auto end = path.find(':', start);
			if (end == std::string::npos)
			{
				end = path.size();
			}
			if (end > start)
			{
				auto candidate = std::filesystem::path{ path.substr(start, end - start) } / program;
				if (isExecutable(candidate))
				{
					return candidate;
				}
			}
			start = end + 1;
		}
		return std::nullopt;
	}

	long PeakChildMemoryKib()
	{
		rusage usage{};
		getrusage(RUSAGE_CHILDREN, &usage);
#ifdef __APPLE__
		constexpr long BytesPerKib{ 1024 };
		return usage.ru_maxrss / BytesPerKib; // macOS reports bytes, Linux kibibytes
#else
		return usage.ru_maxrss; // NOLINT(cppcoreguidelines-pro-type-union-access): glibc declares it in a union
#endif
	}
}
