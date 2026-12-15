#pragma once

#include <core/Result.h>
#include <model/Configuration.h>
#include <model/Ownership.h>
#include <model/Target.h>

#include <nlohmann/json.hpp>

#include <array>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace anpcx
{
	/**
	 * @brief One provider's table, which only that provider understands. It keeps TOML's types and nesting.
	 */
	using ProviderSettings = nlohmann::json;

	/**
	 * @brief One [environments.<name>]: what differs from the rest of anpcx.toml. Empty means no difference.
	 */
	struct NamedEnvironment
	{
		std::string compiler; /**< as `anpcx toolchain use` takes it */
		std::string provider;
		std::string system;
		std::string generator;
		BuildType buildType{ BuildType::Default };
	};

	/** @brief The sections beside [providers.<id>] that hold a component's table, as [<category>.<id>]. */
	inline constexpr std::array<std::string_view, 5> ToolCategories{ "systems", "generators", "caches", "compilers", "tools" };

	/**
	 * @brief The contents of anpcx.toml, or of a single file's metadata block.
	 */
	struct Manifest
	{
		std::string name;
		std::string version{ "0.1.0" };
		CppStandard standard{ CppStandard::Cpp23 };
		std::map<std::string, std::string> dependencies;
		std::vector<std::string> sources; /**< files and directories of the project; empty means src/ */
		std::vector<std::string> include; /**< include directories; empty means include/, if there is one */
		CachePolicy cache{ CachePolicy::Use };
		Jobs jobs{ Jobs::Automatic };
		std::string provider; /**< identifiers as `--provider`, `--system` and `--generator` take them; may be empty */
		std::string system;
		std::string generator;
		BuildType buildType{ BuildType::Default };
		ResolutionMode resolution{ ResolutionMode::Unspecified };
		std::map<std::string, ProviderSettings> providers; /**< by provider identifier */
		std::map<std::string, ProviderSettings> tools;     /**< other components', by "<category>.<id>" */
		std::vector<Target> targets; /**< [target.<name>], by name; empty means one program from `sources` */
		std::map<std::string, NamedEnvironment> environments;
		BuildOwner buildOwner{ BuildOwner::Unspecified };                /**< `[project] mode` */
		DependencyOwner dependencyOwner{ DependencyOwner::Unspecified }; /**< `[package] dependencies` */
	};

	/** @brief The environment used when none is named, if anpcx.toml has it. */
	inline constexpr std::string_view DefaultEnvironment{ "default" };

	/**
	 * @brief Lays an environment's settings over the manifest's own.
	 *
	 * @param manifest Changed in place.
	 * @param name The environment, or empty for `DefaultEnvironment`.
	 * @return A usage error when a named environment is not there.
	 */
	[[nodiscard]] Result<> UseEnvironment(Manifest& manifest, std::string_view name);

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
	 * @brief Reads anpcx.toml. Unknown sections and keys are errors.
	 *
	 * @param text The file contents.
	 * @return The manifest, or what is wrong and on which line.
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
	 * @brief Sets one key of [build]; other lines are kept as they are.
	 *
	 * @param text The manifest text.
	 * @param key The key.
	 * @param value The value as TOML writes it.
	 * @return The new text, or an error when the result would not be a manifest.
	 */
	[[nodiscard]] Result<std::string> EditBuildSetting(std::string_view text, const std::string& key, const std::string& value);

	/**
	 * @brief Sets or removes one dependency; other lines are kept as they are.
	 *
	 * @param text The manifest text.
	 * @param name Package name.
	 * @param version New version, or empty to remove.
	 * @return The new text, or an error when the file writes its dependencies in a way that cannot be edited.
	 */
	[[nodiscard]] Result<std::string>
	EditDependency(std::string_view text, const std::string& name, const std::optional<std::string>& version);
}
