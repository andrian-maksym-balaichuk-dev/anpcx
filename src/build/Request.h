#pragma once

#include <acceleration/CompilerCache.h>
#include <generator/Generator.h>
#include <model/Configuration.h>
#include <package/Request.h>
#include <platform/Process.h>
#include <toolchain/Compiler.h>
#include <workspace/Project.h>

#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace anpcx
{
	/**
	 * @brief The components the user named; empty means detect.
	 */
	struct ComponentChoice
	{
		std::string provider;
		std::string system;
		std::string generator;
		std::string cache;
	};

	/**
	 * @brief What the user allows a build to do.
	 */
	struct BuildPolicies
	{
		NetworkPolicy network{ NetworkPolicy::Online };
		LockPolicy lock{ LockPolicy::Update };
		ReusePolicy reuse{ ReusePolicy::Reuse };
		CachePolicy compilerCache{ CachePolicy::Use };
		ResolutionMode resolution{ ResolutionMode::Unspecified };
	};

	/**
	 * @brief What the user asked for on the command line.
	 */
	struct BuildOptions
	{
		ComponentChoice components;
		BuildOwner mode{ BuildOwner::Unspecified }; /**< --mode: which build description this command uses */
		std::string environmentName;                /**< --env: the [environments.<name>] of anpcx.toml */
		std::string compiler;                       /**< --compiler, as `anpcx toolchain use` takes it */
		std::string identity;    /**< what tells this environment from another; filled when the build is planned */
		std::string environment; /**< directory suffix of the environment; empty for the project's first one */
		BuildConfiguration configuration;
		BuildPolicies policies;
		std::string preset;
		std::string target;
		std::string triple; /**< --target-triple: what a single file is compiled for */
		std::filesystem::path buildDirectory; /**< a directory the user owns; anpcx never wipes it */
		std::vector<std::string> definitions;
		std::vector<std::string> systemArguments;           /**< `args` of the build system's table, for configuring */
		OutputRouting toolOutput{ OutputRouting::Inherit }; /**< `Stderr` keeps stdout for JSON or the program run */
		bool isExplainOnly{ false }; /**< say what a build would redo; configure and compile nothing */
		bool isExplaining{ false };  /**< record why each thing was chosen, for `why` */
	};

	/**
	 * @brief A project that brings its own build file.
	 */
	struct ExistingProject
	{
		Project project;
	};

	/**
	 * @brief An anpcx.toml project; anpcx writes the build file.
	 */
	struct GeneratedProject
	{
		Project project;
	};

	/**
	 * @brief One source file built without a build system.
	 */
	struct SingleFile
	{
		std::filesystem::path file;
		std::vector<std::string> packages; /**< from `--with` */
		std::vector<std::filesystem::path> others{}; /**< the other sources of the same program */
		// The rest is filled when the build is planned, so that the plan and the build see one and the same source.
		std::string content;
		std::filesystem::file_time_type readAt;
		// What the source declares inline.
		std::map<std::string, std::string> dependencies;
		std::map<std::string, ProviderSettings> providers; /**< by provider identifier */
		CppStandard standard{ CppStandard::Cpp23 };
	};

	/**
	 * @brief What is being built.
	 */
	using BuildSource = std::variant<ExistingProject, GeneratedProject, SingleFile>;

	/**
	 * @brief The project behind a source.
	 *
	 * @param source What is being built.
	 * @return The project, or null for a single file.
	 */
	[[nodiscard]] inline const Project* ProjectOf(const BuildSource& source)
	{
		if (const auto* const existing = std::get_if<ExistingProject>(&source))
		{
			return &existing->project;
		}
		const auto* const generated = std::get_if<GeneratedProject>(&source);
		return (generated != nullptr) ? &generated->project : nullptr;
	}

	/**
	 * @brief What a build system knows about its packages at the moment it needs them.
	 */
	struct PackageNeeds
	{
		std::filesystem::path directory;
		std::filesystem::path buildDirectory;
		std::filesystem::path lockfile;
		std::vector<Requirement> requirements;
		std::map<std::string, ProviderSettings> settings; /**< by provider, from anpcx.toml or the file's metadata */
		CppStandard standard{ CppStandard::Unspecified };
		IntegrationRequest integration;
		BuildType declaredBuildType{ BuildType::Default }; /**< what a definition or else the selected preset sets */
		std::string buildTypeProblem;                      /**< why that build type cannot be matched */
		std::string buildTypeConflict;                     /**< the user asked for two different build types */
		bool isUserConfigured{ false };                    /**< the build directory already decides the dependencies */
	};

	/**
	 * @brief Supplied by the application, so that a build system never names a provider. Borrows `context`.
	 */
	struct PackageHook
	{
		void* context{ nullptr };
		Result<PackageEnvironment> (*call)(void* context, const PackageNeeds& needs){ nullptr };

		/**
		 * @brief Prepares the dependencies.
		 *
		 * @param needs What the build system knows.
		 * @return The environment.
		 */
		[[nodiscard]] Result<PackageEnvironment> operator()(const PackageNeeds& needs) const
		{
			return call(context, needs);
		}
	};

	/**
	 * @brief The build system decides: a preset, its environment or a configured directory says which.
	 */
	struct DelegatedGenerator
	{};

	/**
	 * @brief A registered generator that is installed.
	 */
	struct RegisteredGenerator
	{
		const GeneratorEntry* entry{ nullptr };
		std::string_view name; /**< the build system's name for it */
		std::filesystem::path program;
	};

	/**
	 * @brief One the user named that anpcx does not run itself.
	 */
	struct NativeGenerator
	{
		std::string name;
	};

	/**
	 * @brief Which generator a build uses.
	 */
	using GeneratorSelection = std::variant<DelegatedGenerator, RegisteredGenerator, NativeGenerator>;

	/**
	 * @brief Whether and which compiler cache a build uses.
	 */
	struct CacheSelection
	{
		bool isExplicit{ false };
		CachePolicy policy{ CachePolicy::Use }; /**< after the manifest had its say */
		const CacheEntry* entry{ nullptr };     /**< null when none is to be added */
		std::filesystem::path program;
	};

	/**
	 * @brief The compiler of a build anpcx compiles itself.
	 */
	struct CompilerSelection
	{
		const CompilerEntry* entry{ nullptr }; /**< null when the build system chooses */
		std::filesystem::path program;
		std::string stamp; /**< CompilerStamp of the program */
	};

	/**
	 * @brief Everything a build system is given. It borrows all of it for the length of one call.
	 */
	struct BuildRequest
	{
		const BuildSource& source;   // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
		const BuildOptions& options; // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
		PackageHook packages;
		const GeneratorSelection& generator; // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
		const CacheSelection& cache;         // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
		const CompilerSelection& compiler;   // NOLINT(cppcoreguidelines-avoid-const-or-ref-data-members)
		std::span<const GeneratorEntry> generators;
		std::span<const CacheEntry> caches;
		std::span<const std::string_view> providerVariables; /**< environment that belongs in a fingerprint */
	};
}
