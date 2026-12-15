#pragma once

#include <acceleration/CompilerCache.h>
#include <build/System.h>
#include <generator/Generator.h>
#include <package/Provider.h>
#include <tool/Tool.h>
#include <toolchain/Compiler.h>

#include <span>

namespace anpcx
{
	/**
	 * @brief The registered components, in precedence order. Filled in by the composition root only.
	 */
	struct Components
	{
		std::span<const ProviderEntry> providers;
		std::span<const SystemEntry> systems;
		std::span<const GeneratorEntry> generators;
		std::span<const CacheEntry> caches;
		std::span<const CompilerEntry> compilers;
		std::span<const ToolEntry> tools;
	};
}
