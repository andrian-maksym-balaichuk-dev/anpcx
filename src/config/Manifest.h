#pragma once

#include <core/Result.h>
#include <model/Configuration.h>

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief The contents of anpcx.toml, or of a single file's metadata block.
	 */
	struct Manifest
	{
		std::string name;
		std::string version{ "0.1.0" };
		CppStandard standard{ CppStandard::Cpp23 };
		std::map<std::string, std::string> dependencies;
		CachePolicy cache{ CachePolicy::Use };
		Jobs jobs{ Jobs::Automatic };
	};

	/**
	 * @brief A dependency as typed on the command line.
	 */
	struct PackageSpec
	{
		std::string name;
		std::string version;
	};

	/**
	 * @brief Rejects a name that could break out of a generated recipe or build file.
	 *
	 * @param name Project or package name.
	 * @return Whether it is safe.
	 */
	[[nodiscard]] bool IsValidName(std::string_view name);
	/**
	 * @brief Rejects a version that could break out of a generated recipe or build file.
	 *
	 * @param version Version or range.
	 * @return Whether it is safe.
	 */
	[[nodiscard]] bool IsValidVersion(std::string_view version);

	/**
	 * @brief Reads "name" or "name@version"; the version defaults to "*".
	 *
	 * @param spec What the user typed.
	 * @return The package, or a usage error.
	 */
	[[nodiscard]] Result<PackageSpec> ParsePackageSpec(std::string_view spec);

	/**
	 * @brief Reads a strict TOML subset: [section] and key = "string" | integer | boolean.
	 *
	 * @param text The file contents.
	 * @return The manifest, or the first unsupported line.
	 */
	[[nodiscard]] Result<Manifest> ParseManifest(std::string_view text);

	/**
	 * @brief Reads the `// /// script` ... `// ///` block of a single source file.
	 *
	 * @param source The file contents.
	 * @return The manifest; an empty one without a block.
	 */
	[[nodiscard]] Result<Manifest> ParseScriptMetadata(std::string_view source);

	/**
	 * @brief Sets or removes one dependency; other lines are kept as they are.
	 *
	 * @param text The manifest text.
	 * @param name Package name.
	 * @param version New version, or empty to remove.
	 * @return The new text.
	 */
	[[nodiscard]] std::string
	EditDependency(std::string_view text, const std::string& name, const std::optional<std::string>& version);
}
