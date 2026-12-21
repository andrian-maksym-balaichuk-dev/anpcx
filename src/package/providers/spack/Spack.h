#pragma once

#include <integration/Kind.h>
#include <package/Provider.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Spack packages from [dependencies].
	 */
	struct SpackProvider
	{
		/**
		 * @copydoc ProviderEntry::descriptor
		 */
		[[nodiscard]] static consteval ProviderDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "spack" };
			static constexpr std::array<std::string_view, 0> Settings{};
			ProviderDescriptor descriptor;
			descriptor.id = { "spack" };
			descriptor.name = "Spack";
			descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial };
			descriptor.executables = Executables;
			descriptor.settings = Settings;
			descriptor.manifestName = "anpcx.toml";
			descriptor.note = "Spack has no manifest here; list packages under [dependencies] in anpcx.toml";
			descriptor.produces = { IntegrationKind::Toolchain, IntegrationKind::CompilerFlags };
			descriptor.traits = { ProviderTrait::Requirements };
			return descriptor;
		}
		/**
		 * @copydoc ProviderEntry::prepare
		 */
		[[nodiscard]] static Result<PackageEnvironment> Prepare(const PrepareRequest& request);
		/**
		 * @copydoc ProviderEntry::sync
		 */
		[[nodiscard]] static Result<std::optional<SyncResult>> Sync(const SyncRequest& request);
		/**
		 * @copydoc ProviderEntry::tool
		 */
		[[nodiscard]] static Result<int> Tool(const ProviderSettings& settings, std::span<const std::string> arguments);
		/**
		 * @copydoc ProviderEntry::isAvailable
		 */
		[[nodiscard]] static bool IsAvailable();
	};
}
