#pragma once

#include <application/Components.h>
#include <model/Configuration.h>

#include <filesystem>
#include <string>
#include <vector>

namespace anpcx
{
	/**
	 * @brief What a build will do, decided before anything is written or run. Points into the registry.
	 */
	struct BuildPlan
	{
		BuildSource source;
		const SystemEntry* system{ nullptr };
		const ProviderEntry* provider{ nullptr }; /**< null when nothing manages dependencies */
		GeneratorSelection generator;
		std::filesystem::path compiler; /**< single files only; a build system chooses its own */
		CacheSelection cache;
		BuildOptions options;           /**< as asked, with the build type resolved */
		std::vector<std::string> notes; /**< what was decided that the user should know */
	};
}
