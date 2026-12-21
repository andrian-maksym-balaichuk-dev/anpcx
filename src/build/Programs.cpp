#include <build/Programs.h>

#include <build/Definition.h>
#include <build/Executables.h>
#include <platform/Environment.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <thread>
#include <utility>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;

		// The first four bytes of a program on the systems anpcx runs on.
		bool IsProgram(const fs::path& file)
		{
			constexpr std::array<std::array<unsigned char, 4>, 6> Magic{ { { 0x7F, 'E', 'L', 'F' },
				                                                           { 0xCF, 0xFA, 0xED, 0xFE },
				                                                           { 0xCE, 0xFA, 0xED, 0xFE },
				                                                           { 0xCA, 0xFE, 0xBA, 0xBE },
				                                                           { 0xFE, 0xED, 0xFA, 0xCF },
				                                                           { 0xFE, 0xED, 0xFA, 0xCE } } };
			// Objects and shared libraries start with the same bytes as programs.
			const auto extension = file.extension();
			if ((extension == ".o") || (extension == ".so") || (extension == ".dylib"))
			{
				return false;
			}
			if (extension == ".exe")
			{
				return true;
			}
			std::ifstream stream{ file, std::ios::binary };
			std::array<unsigned char, 4> head{};
			stream.read(reinterpret_cast<char*>(head.data()), head.size()); // NOLINT(cppcoreguidelines-pro-type-reinterpret-cast): bytes
			return stream && std::ranges::contains(Magic, head);
		}
	}

	std::vector<std::string> ProgramsIn(const fs::path& directory)
	{
		std::vector<std::string> found;
		std::error_code error;
		for (fs::directory_iterator it{ directory, error }, end; !error && (it != end); it.increment(error))
		{
			if (it->is_regular_file(error) && IsProgram(it->path()))
			{
				found.push_back(it->path().filename().string());
			}
		}
		std::ranges::sort(found);
		return found;
	}

	PackageNeeds FlagNeeds(const Project& project, const BuildOptions& options)
	{
		PackageNeeds needs{ .directory = EnvironmentState(project.state, options.environment),
			                .lockfile = project.root / "anpcx.lock",
			                .integration = CompilerFlagsRequest{} };
		if (project.manifest)
		{
			needs.settings = project.manifest->providers;
		}
		if ((project.dependencies == DependencyOwner::Anpcx) && project.manifest)
		{
			for (const auto& [name, version] : project.manifest->dependencies)
			{
				needs.requirements.push_back({ .name = name, .version = version });
			}
		}
		return needs;
	}

	unsigned JobCount(const Jobs jobs)
	{
		return (jobs == Jobs::Automatic) ? std::max(1U, std::thread::hardware_concurrency()) :
		                                   static_cast<unsigned>(std::to_underlying(jobs));
	}

	Result<fs::path> FindProgram(const fs::path& directory, const std::string& target, const std::string_view noListing)
	{
		if (!target.empty())
		{
			for (const auto* const suffix : { "", ".exe" })
			{
				auto file = directory / (target + suffix);
				if (fs::is_regular_file(file))
				{
					return file;
				}
			}
			return Fail("no program " + target + " in " + directory.string() + " (" + std::string{ noListing } + ")");
		}
		Executables executables;
		for (const auto& name : ProgramsIn(directory)) { executables[name] = directory / name; }
		return ChooseExecutable(executables, target);
	}

	// The variables the package manager's flags take in the conventions of make's own rules.
	Environment FlagEnvironment(const PackageEnvironment& dependencies, const BuildOptions& options)
	{
		Environment environment;
		const auto join = [](const std::string& before, const std::vector<std::string>& words) {
			auto text = before;
			for (const auto& word : words) { text += (text.empty() ? "" : " ") + word; }
			return text;
		};
		if (const auto* const flags = std::get_if<CompilerFlags>(&dependencies.integration))
		{
			environment["CPPFLAGS"] = join(GetEnvironment("CPPFLAGS"), flags->compile);
			environment["LDLIBS"] = join(GetEnvironment("LDLIBS"), flags->link);
		}
		if (!options.components.cache.empty())
		{
			for (const auto& [key, fallback] : { std::pair{ "CC", "cc" }, std::pair{ "CXX", "c++" } })
			{
				const auto compiler = GetEnvironment(key);
				environment[key] = options.components.cache + " " + (compiler.empty() ? fallback : compiler);
			}
		}
		return environment;
	}
}
