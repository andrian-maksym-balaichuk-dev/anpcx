#pragma once

#include <integration/Kind.h>
#include <package/Provider.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief Splits what pkg-config prints into arguments; it escapes spaces the way a shell does.
	 *
	 * @param text Its output.
	 * @return The words.
	 */
	[[nodiscard]] std::vector<std::string> SplitPkgConfigOutput(std::string_view text);

	/**
	 * @brief Libraries that are already installed, found by their pkg-config files. anpcx installs nothing: the
	 *        modules of `[dependencies]` are looked up on every build, so a library installed or upgraded later is seen.
	 */
	struct PkgConfigProvider
	{
		/**
		 * @copydoc ProviderEntry::descriptor
		 */
		[[nodiscard]] static consteval ProviderDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 2> Executables{ "pkg-config", "pkgconf" };
			static constexpr std::array<std::string_view, 3> BuildVariables{ "PKG_CONFIG_PATH", "PKG_CONFIG_LIBDIR",
				                                                             "PKG_CONFIG_SYSROOT_DIR" };
			static constexpr std::array<std::string_view, 2> Settings{ "path", "static" };
			ProviderDescriptor descriptor;
			descriptor.id = { "pkg-config" };
			descriptor.name = "pkg-config";
			descriptor.support = { .linuxHost = SupportLevel::Partial, .macOS = SupportLevel::Partial, .windows = SupportLevel::Partial };
			descriptor.executables = Executables;
			descriptor.manifestName = "anpcx.toml";
			descriptor.note = "pkg-config has no manifest; list its modules under [dependencies] in anpcx.toml";
			descriptor.buildVariables = BuildVariables;
			descriptor.settings = Settings;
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
		 * @copydoc ProviderEntry::tool
		 */
		[[nodiscard]] static Result<int> Tool(const ProviderSettings& settings, std::span<const std::string> arguments);
		/**
		 * @copydoc ProviderEntry::isAvailable
		 */
		[[nodiscard]] static bool IsAvailable();
	};
}
