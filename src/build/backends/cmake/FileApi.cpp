#include <build/backends/cmake/Build.h>

#include <platform/FileSystem.h>

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>

namespace anpcx
{
	namespace
	{
		namespace fs = std::filesystem;
		using Json = nlohmann::json;
		using Executables = std::map<std::string, fs::path>;

		Json Load(const fs::path& file)
		{
			return Json::parse(ReadFile(file).value_or(""), nullptr, false);
		}

		// CMake names index files so that the newest one sorts last.
		fs::path NewestIndex(const fs::path& reply)
		{
			fs::path newest;
			std::error_code error;
			for (fs::directory_iterator it{ reply, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->path().filename().string().starts_with("index-") && (it->path() > newest))
				{
					newest = it->path();
				}
			}
			return newest;
		}

		// Meson writes this at setup; no process is needed to read it.
		Executables ReadMesonExecutables(const Json& targets)
		{
			Executables executables;
			for (const auto& target : targets)
			{
				if (target.value("type", "") == "executable")
				{
					executables[target.value("name", "")] = target.at("filename").at(0).get<std::string>();
				}
			}
			return executables;
		}

		Executables ReadExecutables(const fs::path& buildDirectory, const std::string& configuration)
		{
			if (const auto meson = Load(buildDirectory / "meson-info/intro-targets.json"); !meson.is_discarded())
			{
				return ReadMesonExecutables(meson);
			}
			const auto reply = buildDirectory / ".cmake/api/v1/reply";
			const auto index = Load(NewestIndex(reply));
			Executables executables;
			if (index.is_discarded())
			{
				return executables;
			}
			for (const auto& object : index.at("objects"))
			{
				if (object.value("kind", "") != "codemodel")
				{
					continue;
				}
				const auto model = Load(reply / object.value("jsonFile", ""));
				const auto& configurations = model.at("configurations");
				const auto chosen = std::ranges::find_if(configurations, [&](const Json& entry) {
					return entry.value("name", "") == configuration;
				});
				for (const auto& target : (chosen != configurations.end() ? *chosen : configurations.at(0)).at("targets"))
				{
					const auto info = Load(reply / target.value("jsonFile", ""));
					if (info.value("type", "") == "EXECUTABLE")
					{
						executables[info.value("name", "")] = buildDirectory / info.at("artifacts").at(0).value("path", "");
					}
				}
			}
			return executables;
		}
	}

	Result<fs::path> FindExecutable(const fs::path& buildDirectory, const std::string& target, const std::string& configuration)
	{
		const auto executables = ReadExecutables(buildDirectory, configuration);
		if (!target.empty())
		{
			if (!executables.contains(target))
			{
				return Fail("no executable target named " + target);
			}
			return executables.at(target);
		}
		if (executables.size() == 1)
		{
			return executables.begin()->second;
		}
		if (executables.empty())
		{
			return Fail("no executable target found (for a preconfigured --build-dir, reconfigure once)");
		}
		std::string names;
		for (const auto& [name, path] : executables) { names += " " + name; }
		return Fail("several executables; choose one with --target:" + names, ErrorKind::Usage);
	}
}
