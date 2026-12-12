#include <anpcx/build/Build.h>

#include <anpcx/system/FileSystem.h>

#include <nlohmann/json.hpp>

#include <map>

namespace Anpcx
{
	namespace
	{
		namespace Fs = std::filesystem;
		using Json = nlohmann::json;
		using Executables = std::map<std::string, Fs::path>;

		Json Load(const Fs::path& file)
		{
			return Json::parse(ReadFile(file).value_or(""), nullptr, false);
		}

		// CMake names index files so that the newest one sorts last.
		Fs::path NewestIndex(const Fs::path& reply)
		{
			Fs::path newest;
			std::error_code error;
			for (Fs::directory_iterator it{ reply, error }, end; !error && (it != end); it.increment(error))
			{
				if (it->path().filename().string().starts_with("index-") && (it->path() > newest))
				{
					newest = it->path();
				}
			}
			return newest;
		}

		Executables ReadExecutables(const Fs::path& buildDirectory)
		{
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
				for (const auto& target : model.at("configurations").at(0).at("targets"))
				{
					const auto info = Load(reply / target.value("jsonFile", ""));
					if (info.value("type", "") == "EXECUTABLE")
					{
						executables[info.value("name", "")] =
							buildDirectory / info.at("artifacts").at(0).value("path", "");
					}
				}
			}
			return executables;
		}
	}

	Result<Fs::path> FindExecutable(const Fs::path& buildDirectory, const std::string& target)
	{
		const auto executables = ReadExecutables(buildDirectory);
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
		for (const auto& [name, path] : executables)
		{
			names += " " + name;
		}
		return Fail("several executables; choose one with --target:" + names, ErrorKind::Usage);
	}
}
