#pragma once

#include <application/BuildPlan.h>
#include <application/Components.h>
#include <model/Configuration.h>

namespace anpcx
{
	/**
	 * @brief The `--provider` value that leaves dependencies to the build.
	 */
	inline constexpr std::string_view NoProvider{ "none" };

	/**
	 * @brief Refuses the policies anpcx cannot keep when it does not install the dependencies.
	 *
	 * @param policies What the user demands.
	 * @return Success without demands.
	 */
	[[nodiscard]] Result<> CheckDelegatedPolicies(const BuildPolicies& policies);

	/**
	 * @brief Refuses a build type the provider would have to guess.
	 *
	 * @param provider The provider asked.
	 * @param options What the user asked for.
	 * @param needs What the build system knows.
	 * @return Success when the dependencies will match the build.
	 */
	[[nodiscard]] Result<> CheckBuildType(const ProviderEntry& provider, const BuildOptions& options, const PackageNeeds& needs);

	/**
	 * @brief Finds the project around a directory, recognised by the registered systems' build files.
	 *
	 * @param components The registry.
	 * @param from Directory to search from.
	 * @param asked The build description named for this command.
	 * @return The project, or why there is none.
	 */
	[[nodiscard]] Result<Project>
	FindProject(const Components& components, const std::filesystem::path& from, BuildOwner asked = BuildOwner::Unspecified);

	/**
	 * @brief Chooses the build system of a project.
	 *
	 * @param components The registry.
	 * @param project The project to build.
	 * @param system Identifier the user asked for, or empty to detect.
	 * @return The system; a usage error for an unknown identifier.
	 */
	[[nodiscard]] Result<const SystemEntry*>
	SelectSystem(const Components& components, const Project& project, const std::string& system);

	/**
	 * @brief Chooses the provider of a project's dependencies.
	 *
	 * @param components The registry.
	 * @param project The project being built.
	 * @param provider Identifier the user asked for, or empty to detect.
	 * @return The provider, null when nothing manages dependencies, or why it cannot serve the project.
	 */
	[[nodiscard]] Result<const ProviderEntry*>
	SelectProvider(const Components& components, const Project& project, const std::string& provider);

	/**
	 * @brief Resolves the build type: the option, else what the kind of project needs.
	 *
	 * @param project The project being built.
	 * @param provider The selected provider, or null.
	 * @param chosen What the user asked for.
	 * @return The build type; may stay `Default`.
	 */
	[[nodiscard]] BuildType ResolveBuildType(const Project& project, const ProviderEntry* provider, BuildType chosen);

	/**
	 * @brief Joins what the build system knows with the user's policies.
	 *
	 * @param source What is being built.
	 * @param provider The provider asked.
	 * @param options What the user asked for.
	 * @param needs What the build system knows about its packages.
	 * @return The request.
	 */
	[[nodiscard]] PrepareRequest
	MakePrepareRequest(const BuildSource& source, const ProviderEntry& provider, const BuildOptions& options, const PackageNeeds& needs);

	/**
	 * @brief Notes the environment a project is first built or synchronized in. Call under the project lock.
	 *
	 * @param project The project.
	 * @param options The planned options.
	 * @return An error when it cannot be written.
	 */
	[[nodiscard]] Result<> RecordEnvironment(const Project& project, const BuildOptions& options);

	/**
	 * @brief The lockfile a provider uses: anpcx.lock, or one of its own when another provider wrote that.
	 *
	 * @param provider The provider.
	 * @param shared Where anpcx.lock is; may be empty.
	 * @return The file.
	 */
	[[nodiscard]] std::filesystem::path LockfileOf(const ProviderEntry& provider, const std::filesystem::path& shared);

	/**
	 * @brief Selects and validates what every command on a project shares. Looks no tools up.
	 *
	 * @param components The registry.
	 * @param project The project.
	 * @param asked What the user asked for.
	 * @return The system, provider and build type, or why the request cannot work.
	 */
	[[nodiscard]] Result<BuildPlan> Resolve(const Components& components, const Project& project, const BuildOptions& asked);

	/**
	 * @brief Selects and validates the components for a project. Reads only.
	 *
	 * @param components The registry.
	 * @param project The project to build.
	 * @param options What the user asked for.
	 * @return The plan, or why the request cannot work.
	 */
	[[nodiscard]] Result<BuildPlan> MakePlan(const Components& components, const Project& project, const BuildOptions& options);

	/**
	 * @brief The names a compiler is looked for under, the preferred first.
	 *
	 * @param components The registry.
	 * @param language What it compiles.
	 * @return Only CC or CXX when set; else the system's default name and those of the registered compilers.
	 */
	[[nodiscard]] std::vector<std::string> CompilerNames(const Components& components, Language language);

	/**
	 * @brief Makes a compiler usable that is installed but on no PATH, as Visual Studio's is outside its own prompt.
	 *        Does nothing when one is found already.
	 *
	 * @param components The registry.
	 * @param language What it has to compile.
	 */
	void EnsureCompiler(const Components& components, Language language);

	/**
	 * @brief The plan for one source file.
	 *
	 * @param components The registry.
	 * @param source The file and its extra packages.
	 * @param options What the user asked for.
	 * @return The plan, or why the request cannot work.
	 */
	[[nodiscard]] Result<BuildPlan> MakeFilePlan(const Components& components, SingleFile source, const BuildOptions& options);
}
