#include <platform/Process.h>

#include <platform/CommandLine.h>
#include <platform/windows/Windows.h>

#include <psapi.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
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
			auto* const block = GetEnvironmentStringsW();
			for (const wchar_t* entry = block; (entry != nullptr) && (*entry != L'\0');)
			{
				const std::wstring_view variable{ entry };
				variables.push_back(Narrow(variable));
				entry += variable.size() + 1;
			}
			FreeEnvironmentStringsW(block);
			return variables;
		}

		// Names are not case sensitive here.
		std::wstring EnvironmentBlock(const Environment& added)
		{
			std::map<std::string, std::string> merged;
			for (const auto& variable : Variables())
			{
				// A leading '=' names the per-drive directories; it is part of the name.
				merged[Upper(variable.substr(0, variable.find('=', 1)))] = variable;
			}
			for (const auto& [name, value] : added) { merged[Upper(name)] = name + '=' + value; }
			std::wstring block;
			for (const auto& [name, variable] : merged) { block += Widen(variable) + L'\0'; }
			return block + L'\0';
		}

		std::string Message(const DWORD error)
		{
			return std::system_category().message(static_cast<int>(error));
		}

		struct Launch
		{
			std::filesystem::path application;
			std::string line;
		};

		// Batch files run through the system's cmd.exe, never the one ComSpec names; everything else runs directly.
		Result<Launch> LaunchOf(const std::filesystem::path& program, const std::vector<std::string>& arguments)
		{
			const auto extension = Upper(program.extension().string());
			if ((extension != ".BAT") && (extension != ".CMD"))
			{
				return Launch{ .application = program, .line = WindowsCommandLine(arguments) };
			}
			const auto line = BatchCommandLine(Narrow(program.wstring()), std::span{ arguments }.subspan(1));
			std::array<wchar_t, MAX_PATH> system{};
			if (!line || (GetSystemDirectoryW(system.data(), MAX_PATH) == 0))
			{
				return Fail("cannot run '" + arguments.front() + "': cmd.exe cannot be given these arguments to a batch file unchanged; use an .exe instead");
			}
			return Launch{ .application = std::filesystem::path{ system.data() } / "cmd.exe", .line = *line };
		}
	}

	namespace
	{
		// While anpcx lives its tools are in this job; when it is killed the system ends them all, so that none goes on
		// writing after the locks are gone.
		class ToolJob
		{
		public:
			ToolJob() : m_job{ CreateJobObjectW(nullptr, nullptr) }
			{
				SetLimits(JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE | JOB_OBJECT_LIMIT_BREAKAWAY_OK);
			}

			// The tool ended by itself: a daemon it left running, such as a compiler cache's, may stay.
			~ToolJob()
			{
				SetLimits(0);
			}

			ToolJob(const ToolJob&) = delete;
			ToolJob& operator=(const ToolJob&) = delete;
			ToolJob(ToolJob&&) = delete;
			ToolJob& operator=(ToolJob&&) = delete;

			[[nodiscard]] bool Add(const HANDLE process) const
			{
				return m_job && (AssignProcessToJobObject(m_job.get(), process) != 0);
			}

		private:
			void SetLimits(const DWORD flags) const
			{
				JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
				limits.BasicLimitInformation.LimitFlags = flags;
				if (m_job)
				{
					SetInformationJobObject(m_job.get(), JobObjectExtendedLimitInformation, &limits, sizeof(limits));
				}
			}

			UniqueHandle m_job;
		};

		void ReadAll(const HANDLE pipe, std::string& output)
		{
			std::array<char, PipeChunkBytes> buffer{};
			for (DWORD count{ 0 }; (::ReadFile(pipe, buffer.data(), PipeChunkBytes, &count, nullptr) != 0) && (count > 0);)
			{
				output.append(buffer.data(), count);
			}
		}
	}

	Result<int> Run(const Command& command)
	{
		if (const auto log = GetEnvironment("ANPCX_SPAWN_LOG"); !log.empty()) // benchmarks count processes
		{
			std::ofstream{ log, std::ios::app } << command.arguments.front() << '\n';
		}
		const auto& name = command.arguments.front();
		const auto program = Which(name);
		if (!program)
		{
			return Fail("cannot run '" + name + "': not found");
		}
		ANPCX_TRY(launch, LaunchOf(*program, command.arguments));

		UniqueHandle readEnd;
		UniqueHandle writeEnd;
		if (command.capture != nullptr)
		{
			SECURITY_ATTRIBUTES inherited{ .nLength = sizeof(SECURITY_ATTRIBUTES), .lpSecurityDescriptor = nullptr, .bInheritHandle = TRUE };
			HANDLE read{ nullptr };
			HANDLE write{ nullptr };
			const auto isOpen = CreatePipe(&read, &write, &inherited, 0) != 0;
			readEnd.reset(read);
			writeEnd.reset(write);
			if (!isOpen || (SetHandleInformation(readEnd.get(), HANDLE_FLAG_INHERIT, 0) == 0))
			{
				return Fail("pipe failed: " + Message(GetLastError()));
			}
		}
		STARTUPINFOW startup{};
		startup.cb = sizeof(startup);
		startup.dwFlags = STARTF_USESTDHANDLES;
		startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
		startup.hStdError = (writeEnd && command.areErrorsCaptured) ? writeEnd.get() : GetStdHandle(STD_ERROR_HANDLE);
		startup.hStdOutput = writeEnd ?
		    writeEnd.get() :
		    GetStdHandle((command.output == OutputRouting::Stderr) ? STD_ERROR_HANDLE : STD_OUTPUT_HANDLE);

		UniqueHandle input;
		if (!command.input.empty())
		{
			SECURITY_ATTRIBUTES inherited{ .nLength = sizeof(SECURITY_ATTRIBUTES), .lpSecurityDescriptor = nullptr, .bInheritHandle = TRUE };
			const auto file =
			    CreateFileW(command.input.c_str(), GENERIC_READ, FILE_SHARE_READ, &inherited, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			if (file == INVALID_HANDLE_VALUE)
			{
				return Fail("cannot read " + command.input.string() + ": " + Message(GetLastError()));
			}
			input.reset(file);
			startup.hStdInput = input.get();
		}
		auto line = Widen(launch.line);
		auto block = command.environment.empty() ? std::wstring{} : EnvironmentBlock(command.environment);
		PROCESS_INFORMATION started{};
		// Suspended until it is in the job, so that nothing it starts can be outside.
		if (CreateProcessW(
		        launch.application.c_str(), line.data(), nullptr, nullptr, TRUE,
		        CREATE_UNICODE_ENVIRONMENT | CREATE_SUSPENDED, block.empty() ? nullptr : block.data(),
		        command.directory.empty() ? nullptr : command.directory.c_str(), &startup, &started) == 0)
		{
			return Fail("cannot run '" + name + "': " + Message(GetLastError()));
		}
		const UniqueHandle process{ started.hProcess };
		const UniqueHandle thread{ started.hThread };
		const ToolJob job;
		if (!job.Add(process.get()) || (ResumeThread(thread.get()) == static_cast<DWORD>(-1)))
		{
			const auto reason = Message(GetLastError());
			TerminateProcess(process.get(), 1);
			return Fail("cannot run '" + name + "': " + reason);
		}
		writeEnd.reset(); // or reading would wait for anpcx itself
		if (command.capture != nullptr)
		{
			ReadAll(readEnd.get(), *command.capture);
		}
		DWORD code{ 1 };
		if ((WaitForSingleObject(process.get(), INFINITE) != WAIT_OBJECT_0) || (GetExitCodeProcess(process.get(), &code) == 0))
		{
			return Fail("cannot wait for '" + name + "': " + Message(GetLastError()));
		}
		PROCESS_MEMORY_COUNTERS memory{};
		if (GetProcessMemoryInfo(process.get(), &memory, sizeof(memory)) != 0)
		{
			peakChildBytes = (std::max)(peakChildBytes, memory.PeakWorkingSetSize);
		}
		return static_cast<int>(code);
	}

	long PhysicalMemoryKib()
	{
		MEMORYSTATUSEX status{};
		status.dwLength = sizeof(status);
		constexpr DWORDLONG BytesPerKib{ 1024 };
		return (GlobalMemoryStatusEx(&status) != 0) ? static_cast<long>(status.ullTotalPhys / BytesPerKib) : 0;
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
		const auto wide = Widen(name);
		std::wstring value;
		// The size may change between the two calls only if another thread sets it, and anpcx has none.
		value.resize(GetEnvironmentVariableW(wide.c_str(), nullptr, 0));
		value.resize(value.empty() ? 0 : GetEnvironmentVariableW(wide.c_str(), value.data(), static_cast<DWORD>(value.size())));
		return Narrow(value);
	}

	void SetEnvironment(const std::string& name, const std::string& value)
	{
		SetEnvironmentVariableW(Widen(name).c_str(), Widen(value).c_str());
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
			return withExtension(program);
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
