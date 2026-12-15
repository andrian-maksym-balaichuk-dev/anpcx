#include <build/Definition.h>

namespace anpcx
{
	std::optional<std::string> DefinedValue(const BuildOptions& options, const std::string_view name)
	{
		std::optional<std::string> value;
		for (const std::string_view definition : options.definitions)
		{
			const auto equals = definition.find('=');
			if ((equals != std::string_view::npos) && (definition.substr(0, definition.find_first_of(":=")) == name))
			{
				value = definition.substr(equals + 1);
			}
		}
		return value;
	}

	Result<>
	CheckHeaders(const BuildRequest& request, const GeneratorEntry* const generator, const std::filesystem::path& directory, Environment& environment)
	{
		const auto* const project = ProjectOf(request.source);
		if ((generator == nullptr) || generator->descriptor.dependencyLog.empty() || (project == nullptr) || !project->manifest)
		{
			return {};
		}
		const auto& tools = project->manifest->tools;
		const auto table = tools.find("generators." + std::string{ generator->descriptor.id.value });
		if ((table == tools.end()) || !table->second.value("strict-headers", false))
		{
			return {};
		}
		if (!request.options.buildDirectory.empty())
		{
			return Fail("strict-headers cannot change an external build directory", ErrorKind::Usage);
		}
		// Native dependency logs omit negative lookups. A missing log forces fresh scans.
		std::error_code error;
		std::filesystem::remove(directory / generator->descriptor.dependencyLog, error);
		if (error)
		{
			return Fail("cannot reset dependencies: " + error.message());
		}
		for (const auto& cache : request.caches)
		{
			const auto guard = cache.noDirectVariable.empty() ? cache.refreshVariable : cache.noDirectVariable;
			if (!guard.empty())
			{
				environment[std::string{ guard }] = "1";
			}
		}
		return {};
	}

	void DeclareBuildType(PackageNeeds& needs, const BuildOptions& options, const std::string& definition, const BuildType type)
	{
		needs.declaredBuildType = type;
		needs.buildTypeProblem = (type == BuildType::Default) ? "-D" + definition + " names no build type anpcx knows" : "";
		const auto asked = options.configuration.buildType;
		if ((asked != BuildType::Default) && (asked != type))
		{
			needs.buildTypeConflict = "-D" + definition + " contradicts the build type " +
			    std::string{ ToString(asked) } + "; pass only one of them";
		}
	}
}
