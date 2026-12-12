#include <build/Executables.h>

namespace anpcx
{
	Result<std::filesystem::path> ChooseExecutable(const Executables& executables, const std::string& target)
	{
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
