#pragma once

#include <compare>
#include <string_view>

namespace anpcx
{
	/**
	 * @brief The identifier of one kind of component; identifiers of different kinds do not mix.
	 */
	template <class Tag> struct Id
	{
		std::string_view value; /**< points into static storage */

		constexpr auto operator<=>(const Id&) const = default;
	};

	using ProviderId = Id<struct ProviderTag>;
	using SystemId = Id<struct SystemTag>;
	using GeneratorId = Id<struct GeneratorTag>;
	using CacheId = Id<struct CacheTag>;
	using CompilerId = Id<struct CompilerTag>;
	using ToolId = Id<struct ToolTag>;
}
