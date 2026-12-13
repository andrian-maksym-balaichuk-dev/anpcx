#pragma once

#include <application/Components.h>
#include <model/Configuration.h>

#include <filesystem>
#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief One choice the planner made, recorded where it was made.
	 */
	struct Decision
	{
		std::string subject; /**< "provider", "build system", "generator", ... */
		std::string value;
		std::string reason;
	};

	/**
	 * @brief What a build will do, decided before anything is written or run. Points into the registry.
	 */
	struct BuildPlan
	{
		BuildSource source;
		const SystemEntry* system{ nullptr };
		const ProviderEntry* provider{ nullptr }; /**< null when nothing manages dependencies */
		GeneratorSelection generator;
		CompilerSelection compiler; /**< single files only; a build system chooses its own */
		CacheSelection cache;
		BuildOptions options;            /**< as asked, with the build type resolved */
		std::vector<std::string> notes;  /**< what was decided that the user should know */
		std::vector<Decision> decisions; /**< for `why` */
	};
}
