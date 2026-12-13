#include <platform/Process.h>

#include <platform/CommandLine.h>
#include <platform/windows/Windows.h>

#include <psapi.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdlib>
#include <system_error>

namespace anpcx
{
	namespace
	{
		constexpr DWORD PipeChunkBytes{ 4096 };
		constexpr SIZE_T BytesPerKib{ 1024 };

		SIZE_T peakChildBytes{ 0 }; // NOLINT: anpcx runs one child at a time

		std::string Upper(std::string text)
		{
			std::ranges::transform(text, text.begin(), [](const unsigned char c) {
				return static_cast<char>(std::toupper(c));
			});
			return text;
		}

		std::vector<std::string> Variables()
		{
			std::vector<std::string> variables;
			auto* const block = GetEnvironmentStringsA();
			for (const char* entry = block; (entry != nullptr) && (*entry != '\0'); entry += variables.back().size() + 1)
			{
				variables.emplace_back(entry);
			}
			FreeEnvironmentStringsA(block);
			return variables;
		}

		// Names are not case sensitive here.
		std::string EnvironmentBlock(const Environment& added)
		{
			std::map<std::string, std::string> merged;
			for (const auto& variable : Variables())
			{
				// A leading '=' names the per-drive directories; it is part of the name.
				merged[Upper(variable.substr(0, variable.find('=', 1)))] = variable;
			}
			for (const auto& [name, value] : added) { merged[Upper(name)] = name + '=' + value; }
			std::string block;
			for (const auto& [name, variable] : merged) { block += variable + '\0'; }
			return block + '\0';
		}

		std::string Message(const DWORD error)
		{
			return std::system_category().message(static_cast<int>(error));
		}
	}

	Result<int> Run(const Command& command)
	{
		const auto program = Which(command.arguments.front());
		if (!program)
		{
			return Fail("cannot run '" + command.arguments.front() + "': not found");
		}
		// Batch files go through cmd.exe, which reads arguments differently and can be made to run commands.
		const auto extension = Upper(program->extension().string());
		if ((extension == ".BAT") || (extension == ".CMD"))
		{
			return Fail("cannot run '" + command.arguments.front() + "': batch files are not run");
		}

		SECURITY_ATTRIBUTES inherited{ .nLength = sizeof(SECURITY_ATTRIBUTES), .lpSecurityDescriptor = nullptr, .bInheritHandle = TRUE };
		HANDLE readEnd{ nullptr };
		HANDLE writeEnd{ nullptr };
		if (command.capture != nullptr)
		{
			if (CreatePipe(&readEnd, &writeEnd, &inherited, 0) == 0)
			{
				return Fail("pipe failed");
			}
			SetHandleInformation(readEnd, HANDLE_FLAG_INHERIT, 0);
		}
		STARTUPINFOA startup{};
		startup.cb = sizeof(startup);
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
		startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
		startup.hStdOutput = (command.capture != nullptr) ?
		    writeEnd :
		    GetStdHandle((command.output == OutputRouting::Stderr) ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);

		auto line = WindowsCommandLine(command.arguments);
		auto block = command.environment.empty() ? std::string{} : EnvironmentBlock(command.environment);
		PROCESS_INFORMATION process{};
		const auto started = CreateProcessA(
		    program->string().c_str(), line.data(), nullptr, nullptr, TRUE, 0, block.empty() ? nullptr : block.data(),
		    nullptr, &startup, &process);
		const auto error = GetLastError();
		if (command.capture != nullptr)
		{
			CloseHandle(writeEnd);
		}
		if ((started != 0) && (command.capture != nullptr))
		{
			std::array<char, PipeChunkBytes> buffer{};
			for (DWORD count{ 0 }; (::ReadFile(readEnd, buffer.data(), PipeChunkBytes, &count, nullptr) != 0) && (count > 0);)
			{
				command.capture->append(buffer.data(), count);
			}
		}
		if (command.capture != nullptr)
		{
			CloseHandle(readEnd);
		}
		if (started == 0)
		{
			return Fail("cannot run '" + command.arguments.front() + "': " + Message(error));
		}
		DWORD code{ 1 };
		WaitForSingleObject(process.hProcess, INFINITE);
		GetExitCodeProcess(process.hProcess, &code);
		PROCESS_MEMORY_COUNTERS memory{};
		if (GetProcessMemoryInfo(process.hProcess, &memory, sizeof(memory)) != 0)
		{
			peakChildBytes = (std::max)(peakChildBytes, memory.PeakWorkingSetSize);
		}
		CloseHandle(process.hThread);
		CloseHandle(process.hProcess);
		return static_cast<int>(code);
	}

	Environment EnvironmentWithPrefix(const std::string_view prefix)
	{
		Environment found;
		const auto wanted = Upper(std::string{ prefix });
		for (const auto& variable : Variables())
		{
			const auto equals = variable.find('=', 1);
			if ((equals != std::string::npos) && Upper(variable).starts_with(wanted))
			{
				found.emplace(variable.substr(0, equals), variable.substr(equals + 1));
			}
		}
		return found;
	}

	std::string GetEnvironment(const std::string& name)
	{
		const auto* const value = std::getenv(name.c_str());
		return (value != nullptr) ? value : "";
	}

	// As cmd.exe does: the name as written when it has an extension, else each of PATHEXT.
	std::optional<std::filesystem::path> Which(const std::string_view program)
	{
		std::vector<std::string> extensions;
		if (std::filesystem::path{ program }.has_extension())
		{
			extensions.emplace_back();
		}
		auto known = GetEnvironment("PATHEXT");
		known = known.empty() ? ".COM;.EXE;.BAT;.CMD" : known;
		for (std::size_t start{ 0 }; start < known.size();)
		{
			const auto end = (std::min)(known.find(';', start), known.size());
			extensions.push_back(known.substr(start, end - start));
			start = end + 1;
		}
		const auto withExtension = [&](const std::filesystem::path& base) -> std::optional<std::filesystem::path> {
			for (const auto& extension : extensions)
			{
				auto candidate = base;
				candidate += extension;
				std::error_code error;
				if (std::filesystem::is_regular_file(candidate, error))
				{
					return candidate;
				}
			}
			return std::nullopt;
		};
		if (program.find_first_of("/\\") != std::string_view::npos)
		{
			const auto found = withExtension(program);
			return found ? found : std::optional{ std::filesystem::path{ program } };
		}
		const auto path = GetEnvironment("PATH");
		for (std::size_t start{ 0 }; start < path.size();)
		{
			const auto end = (std::min)(path.find(';', start), path.size());
			if (end > start)
			{
				if (auto found = withExtension(std::filesystem::path{ path.substr(start, end - start) } / program))
				{
					return found;
				}
			}
			start = end + 1;
		}
		return std::nullopt;
	}

	long PeakChildMemoryKib()
	{
		return static_cast<long>(peakChildBytes / BytesPerKib);
	}
}
