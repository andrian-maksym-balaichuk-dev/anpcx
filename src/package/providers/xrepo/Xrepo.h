#pragma once

#include <integration/Kind.h>
#include <package/Provider.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Xmake's package repository, for [dependencies]; xrepo says which flags each package needs.
	 */
	struct XrepoProvider
	{
		/**
		 * @copydoc ProviderEntry::descriptor
		 */
		[[nodiscard]] static consteval ProviderDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "xrepo" };
			static constexpr std::array<std::string_view, 0> Settings{};
			ProviderDescriptor descriptor;
			descriptor.id = { "xrepo" };
			descriptor.name = "xrepo";
			descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial };
			descriptor.executables = Executables;
			descriptor.settings = Settings;
			descriptor.manifestName = "anpcx.toml";
			descriptor.note = "xrepo has no manifest here; list packages under [dependencies] in anpcx.toml";
			descriptor.produces = { IntegrationKind::CompilerFlags };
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
