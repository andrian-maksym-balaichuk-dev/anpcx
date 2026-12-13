#pragma once

#include <integration/Kind.h>
#include <package/Environment.h>
#include <registry/Descriptor.h>

namespace anpcx
{
	/**
	 * @brief What a provider is like, as opposed to what it can be asked to do.
	 */
	enum class ProviderTrait : std::uint8_t
	{
		Requirements,   /**< installs the [dependencies] of anpcx.toml and of single files */
		NeedsBuildType, /**< a project with its manifest is built as Release unless told otherwise */
		Offline,        /**< can prepare without the network */
		Refresh,        /**< can resolve again on demand */
		NativeInBuild   /**< its own manifest is installed by the build system, where anpcx cannot force policies */
	};

	/**
	 * @brief The constant facts about a provider. `markers` are in ascending precedence.
	 */
	struct ProviderDescriptor : Descriptor<ProviderId>
	{
		std::string_view manifestName;                    /**< for messages */
		std::string_view homeVariable;                    /**< listed by `env`; may be empty */
		std::string_view note;                            /**< said by `inspect` when its manifest is there */
		std::span<const std::string_view> buildVariables; /**< environment that changes what it configures */
		EnumSet<IntegrationKind> produces;
		EnumSet<ProviderTrait> traits;
	};
}
