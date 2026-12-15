#include <build/Programs.h>

#include <platform/Environment.h>

#include <algorithm>
#include <array>
#include <fstream>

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
			if (file.extension() == ".exe")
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
