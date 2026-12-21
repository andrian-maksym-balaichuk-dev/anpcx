#pragma once

#include <integration/Kind.h>
#include <package/Provider.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief The default environment of the project's pixi.toml, installed by pixi.
	 */
	struct PixiProvider
	{
		/**
		 * @copydoc ProviderEntry::descriptor
		 */
		[[nodiscard]] static consteval ProviderDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "pixi" };
			static constexpr std::array<std::string_view, 1> Markers{ "pixi.toml" };
			static constexpr std::array<std::string_view, 1> Settings{ "channels" };
			ProviderDescriptor descriptor;
			descriptor.id = { "pixi" };
			descriptor.name = "pixi";
			descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial };
			descriptor.executables = Executables;
			descriptor.settings = Settings;
			descriptor.markers = Markers;
			descriptor.manifestName = "pixi.toml";
			descriptor.note =
			    "pixi installs what pixi.toml lists, or [dependencies] of anpcx.toml when there is no pixi.toml";
			descriptor.produces = { IntegrationKind::Toolchain, IntegrationKind::CompilerFlags };
			descriptor.traits = { ProviderTrait::Requirements, ProviderTrait::Offline };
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
		 * @copydoc ProviderEntry::lock
		 */
		[[nodiscard]] static Result<std::optional<LockResult>> Lock(const LockRequest& request);
		/**
		 * @copydoc ProviderEntry::graph
		 */
		[[nodiscard]] static Result<std::optional<DependencyGraph>> Graph(const SyncRequest& request);
		/**
		 * @copydoc ProviderEntry::ownsLockfile
		 */
		[[nodiscard]] static bool OwnsLockfile(std::string_view text);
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
