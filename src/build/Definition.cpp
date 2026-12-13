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
