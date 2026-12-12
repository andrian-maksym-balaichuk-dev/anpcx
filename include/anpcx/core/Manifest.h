#pragma once

#include <anpcx/core/Error.h>

#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace anpcx
{
	struct Manifest
	{
		std::string name;
		std::string version{ "0.1.0" };
		int standard{ 23 };
		std::map<std::string, std::string> dependencies;
		bool cache{ true };
		int jobs{ 0 }; // 0 = automatic
	};

	struct PackageSpec
	{
		std::string name;
		std::string version;
	};

	// Both reject anything that could break out of a generated conanfile or CMakeLists.txt.
	[[nodiscard]] bool IsValidName(std::string_view name);
	[[nodiscard]] bool IsValidVersion(std::string_view version);

	// "name" or "name@version"; the version defaults to "*".
	[[nodiscard]] Result<PackageSpec> ParsePackageSpec(std::string_view spec);

	// One `[requires]` line of a conanfile; version ranges need brackets there.
	[[nodiscard]] std::string RequirementLine(const std::string& name, const std::string& version);

	// A strict TOML subset: [section] and key = "string" | integer | boolean.
	[[nodiscard]] Result<Manifest> ParseManifest(std::string_view text);

	// The `// /// script` ... `// ///` block of a single source file; empty Manifest without one.
	[[nodiscard]] Result<Manifest> ParseScriptMetadata(std::string_view source);

	// Sets the dependency, or removes it when `version` is empty. Other lines are kept as they are.
	[[nodiscard]] std::string
	EditDependency(std::string_view text, const std::string& name, const std::optional<std::string>& version);
}
