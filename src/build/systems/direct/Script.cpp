#include <build/systems/direct/Script.h>

#include <acceleration/CompilerCache.h>
#include <artifact/Cache.h>
#include <build/systems/direct/Inputs.h>
#include <config/Manifest.h>
#include <core/Hash.h>
#include <core/Text.h>
#include <platform/Environment.h>
#include <platform/FileSystem.h>
#include <platform/Host.h>
#include <platform/Native.h>
#include <platform/Process.h>
#include <toolchain/Compiler.h>

#include <sstream>
#include <utility>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Arguments = std::vector<std::string>;

		constexpr std::size_t IdentityLength{ 16 };

		struct Source
		{
			const SingleFile& file; // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
			std::map<std::string, std::string> dependencies; /**< those of --with added */
			Language language{ Language::Cxx };
		};

		void AppendWords(Arguments& arguments, const std::string& variable)
		{
			std::istringstream words{ GetEnvironment(variable) };
			for (std::string word; words >> word;) { arguments.push_back(word); }
		}

		Result<CompilerFlags> CollectFlags(const Source& source, const BuildRequest& request, const fs::path& directory)
		{
			const auto& options = request.options;
			CompilerFlags flags;
			const auto isC = source.language == Language::C;
			if (!source.dependencies.empty())
			{
				PackageNeeds needs{ .directory = directory,
					                .lockfile = directory / "anpcx.lock",
					                .settings = source.file.providers,
					                .standard = source.file.standard,
					                .integration = CompilerFlagsRequest{ .language = source.language } };
				for (const auto& [name, version] : source.dependencies)
				{
					needs.requirements.push_back({ .name = name, .version = version });
				}
				ANPCX_TRY(dependencies, request.packages(needs));
				const auto* const found = std::get_if<CompilerFlags>(&dependencies.integration);
				if (found == nullptr)
				{
					return Fail("the provider gave no compiler flags for these dependencies", ErrorKind::NotImplemented);
				}
				flags.compile.insert(flags.compile.end(), found->compile.begin(), found->compile.end());
				flags.link = found->link;
			}
			// As CMake does: CFLAGS/CXXFLAGS and LDFLAGS add to the defaults.
			AppendWords(flags.compile, "CPPFLAGS");
			AppendWords(flags.compile, isC ? "CFLAGS" : "CXXFLAGS");
			for (const auto& definition : options.definitions) { flags.compile.push_back("-D" + definition); }
			AppendWords(flags.link, "LDFLAGS");
			return flags;
		}

		// Where the compiler looks without being told; GCC and Clang print it. Empty when it does not say.
		Arguments SystemDirectories(const CompileRequest& request)
		{
			Arguments command{ request.compiler.string(), "-E", "-v", "-x", (request.language == Language::C) ? "c" : "c++" };
			command.insert(command.end(), request.compileFlags.begin(), request.compileFlags.end());
			command.emplace_back(NullDevice);
			std::string printed;
			Arguments directories;
			if (!Run({ .arguments = command, .capture = &printed, .areErrorsCaptured = true }))
			{
				return directories;
			}
			auto isListed = false;
			for (const auto raw : SplitLines(printed))
			{
				const auto line = Trim(raw);
				if (line.starts_with("End of search list"))
				{
					break;
				}
				if (isListed && !line.ends_with("(framework directory)"))
				{
					directories.emplace_back(line);
				}
				isListed = isListed || line.starts_with("#include <...> search starts here");
			}
			return directories;
		}

		// Publishes what the compiler left in `staging`: the binary and, from Apple's -g, its debug bundle.
		Result<> Publish(const fs::path& staging, const fs::path& binary)
		{
			std::error_code error;
			auto symbols = binary.filename();
			symbols += ".dSYM";
			if (fs::exists(staging / symbols))
			{
				fs::remove_all(binary.parent_path() / symbols, error);
				fs::rename(staging / symbols, binary.parent_path() / symbols, error);
			}
			const auto database = fs::path{ binary }.replace_extension(".pdb");
			if (fs::exists(staging / database.filename()))
			{
				fs::rename(staging / database.filename(), database, error);
			}
			error = MoveOver(staging / binary.filename(), binary);
			if (error)
			{
				return Fail("cannot write " + binary.string() + ": " + error.message());
			}
			return {};
		}

		// Compiles and links in `staging`, then publishes. The object stays beside the binary: on macOS the binary's
		// debug information points at it.
		Result<> CompileIn(
		    const fs::path& staging,
		    const CompilerEntry& compiler,
		    CompileRequest request,
		    const CacheSelection& cache,
		    const fs::path& binary,
		    const fs::path& record,
		    const fs::file_time_type startedAt,
		    BuildResult& report)
		{
			auto object = binary;
			object += ObjectSuffix;
			BinaryInputs inputs{
				.source = request.source, .compileFlags = request.compileFlags, .linkFlags = request.linkFlags, .startedAt = startedAt
			};
			request.output = object;
			request.dependencyFile = staging / "headers.d";
			auto command = compiler.compile(request);
			Environment environment;
			const auto statisticsLog = staging / "cache.log";
			// Its direct mode misses a new header that is found before the one used last time, so a cache that cannot
			// turn it off is left out.
			if ((cache.entry != nullptr) && cache.entry->noDirectVariable.empty())
			{
				report.notes.push_back(
				    std::string{ cache.entry->descriptor.name } + " is not used for single files: it may return an object made before a header was shadowed");
			}
			else if (cache.entry != nullptr)
			{
				command.insert(command.begin(), cache.program.string());
				report.compilerCache = std::string{ cache.entry->descriptor.id.value };
				if (!cache.entry->statisticsVariable.empty())
				{
					environment[std::string{ cache.entry->statisticsVariable }] = statisticsLog.string();
				}
				environment[std::string{ cache.entry->noDirectVariable }] = "1";
			}
			std::string printed;
			ANPCX_TRY(
			    compiled,
			    Run({ .arguments = command,
			          .environment = environment,
			          .capture = compiler.areHeadersOnStdout ? &printed : nullptr,
			          .output = OutputRouting::Stderr }));
			if ((cache.entry != nullptr) && (cache.entry->read != nullptr))
			{
				if (const auto log = ReadFile(statisticsLog))
				{
					report.statistics = cache.entry->read(*log);
				}
			}
			if (compiled != 0)
			{
				return Fail({ .message = "compilation failed", .kind = ErrorKind::Failed, .code = "build-failed" });
			}
			inputs.headers =
			    compiler.headers(compiler.areHeadersOnStdout ? printed : ReadFile(request.dependencyFile).value_or(""));

			if (compiler.driver == CompilerDriver::Gnu)
			{
				inputs.systemDirectories = SystemDirectories(request);
			}

			request.source = object;
			request.output = staging / binary.filename();
			// cl's linker prints its errors to stdout, so only the others are captured.
			const auto isTraced = compiler.driver == CompilerDriver::Gnu;
			ANPCX_TRY(linked, Run({ .arguments = compiler.link(request), .capture = isTraced ? &inputs.linkTrace : nullptr, .output = OutputRouting::Stderr }));
			if (linked != 0)
			{
				return Fail("linking failed", ErrorKind::Failed);
			}
			// The old record must never stand beside the new binary.
			std::error_code error;
			fs::remove(record, error);
			ANPCX_CHECK(Publish(staging, binary));
			// Without a record the binary runs now and is built again next time.
			const auto recorded = RecordInputs(inputs);
			return recorded ? WriteFile(record, *recorded) : Result<>{};
		}

		// The caller holds the directory's lock, so a temporary file there was left by a process that was killed.
		void RemoveLeftovers(const fs::path& directory)
		{
			std::error_code error;
			std::vector<fs::path> leftovers;
			for (fs::directory_iterator it{ directory, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->path().filename().string().contains(".tmp"))
				{
					leftovers.push_back(it->path());
				}
			}
			for (const auto& leftover : leftovers) { fs::remove_all(leftover, error); }
		}

		Result<> Compile(
		    const CompilerEntry& compiler,
		    const CompileRequest& request,
		    const CacheSelection& cache,
		    const fs::path& binary,
		    const fs::path& record,
		    const fs::file_time_type startedAt,
		    BuildResult& report)
		{
			RemoveLeftovers(binary.parent_path());
			// Link in a private directory, then publish: a concurrent run never sees a partial binary.
			const auto staging = TemporarySibling(binary);
			std::error_code error;
			fs::create_directories(staging, error);
			if (error)
			{
				return Fail("cannot create " + staging.string() + ": " + error.message());
			}
			auto result = CompileIn(staging, compiler, request, cache, binary, record, startedAt, report);
			fs::remove_all(staging, error);
			return result;
		}
	}

	Result<BuildResult> DirectSystem::Build(const BuildRequest& request)
	{
		const auto* const single = std::get_if<SingleFile>(&request.source);
		if (single == nullptr)
		{
			return Fail("direct compilation builds single files", ErrorKind::NotImplemented);
		}
		Source source{ .file = *single,
			           .dependencies = single->dependencies,
			           .language = (single->file.extension() == ".c") ? Language::C : Language::Cxx };
		for (const auto& spec : single->packages)
		{
			ANPCX_TRY(package, ParsePackageSpec(spec));
			source.dependencies[package.name] = package.version;
		}
		if (request.compiler.entry == nullptr)
		{
			return Fail("no compiler was chosen for " + single->file.string());
		}
		ANPCX_TRY(inUse, HoldCache());
		static_cast<void>(inUse); // held for this call only; the binary gets a lease of its own

		// One directory per file holds its lockfile and binaries.
		const auto directory = CacheRoot() / "scripts" / Sha256(source.file.file.string()).substr(0, IdentityLength);
		std::error_code error;
		fs::create_directories(directory, error);
		if (error)
		{
			return Fail("cannot create " + directory.string() + ": " + error.message());
		}
		// Kept by the caller while the binary runs, so that `cache clean` leaves this file's directory.
		ANPCX_TRY(running, HoldEntry(directory));
		// Runs of one file share a conanfile and lockfile here, and need compiling only once.
		ANPCX_TRY(lock, FileLock::Acquire(directory / "lock"));
		static_cast<void>(lock); // held to the end of the scope
		ANPCX_TRY(flags, CollectFlags(source, request, directory));

		const auto& compiler = *request.compiler.entry;
		const CompileRequest compile{ .compiler = request.compiler.program,
			                          .source = source.file.file,
			                          .language = source.language,
			                          .standard = source.file.standard,
			                          .buildType = request.options.configuration.buildType,
			                          .compileFlags = flags.compile,
			                          .linkFlags = flags.link };

		// Bump the number when what a binary or its record holds changes.
		auto identity = "anpcx script 2" + std::string{ HostName() } + '\0' + request.compiler.stamp + '\0' + single->content;
		// The cache is not part of it: turning it off builds the same binary.
		auto arguments = compiler.compile(compile);
		const auto link = compiler.link(compile);
		arguments.insert(arguments.end(), link.begin(), link.end());
		for (const auto& argument : arguments)
		{
			identity += '\0';
			identity += argument;
		}
		const auto key = Sha256(identity).substr(0, IdentityLength);
		BuildResult report{ .buildDirectory = directory,
			                .executable = directory / ("app-" + key + std::string{ ExecutableSuffix }),
			                .lease = std::move(running) };
		const auto record = directory / ("app-" + key + ".json");
		if (fs::is_regular_file(report.executable, error) && AreInputsUnchanged(ReadFile(record).value_or("")))
		{
			return report;
		}
		ANPCX_CHECK(Compile(compiler, compile, request.cache, report.executable, record, single->readAt, report));
		report.compile = CompileStatus::Compiled;
		return report;
	}
}
