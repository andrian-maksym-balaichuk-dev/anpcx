#pragma once

#include <model/DependencyGraph.h>
#include <package/Descriptor.h>
#include <package/Request.h>

#include <concepts>
#include <optional>
#include <span>

namespace anpcx
{
	/**
	 * @brief What `sync` installed.
	 */
	struct SyncResult
	{
		std::size_t dependencies{ 0 };
		EnvironmentStatus status{ EnvironmentStatus::Reused };
	};

	/**
	 * @brief The lockfile `lock` wrote.
	 */
	struct LockResult
	{
		std::filesystem::path lockfile;
	};

	/**
	 * @brief One registered provider: constant data and plain functions, so nothing is constructed to list it.
	 */
	struct ProviderEntry
	{
		ProviderDescriptor descriptor;
		/**
		 * @brief Makes the dependencies ready for a build.
		 *
		 * @param request What to resolve.
		 * @return The environment; NoIntegration when there is nothing to add.
		 */
		Result<PackageEnvironment> (*prepare)(const PrepareRequest& request){ nullptr };
		/**
		 * @brief Installs without a build; null when unsupported.
		 *
		 * @param request What to resolve.
		 * @return What was installed; empty when there is nothing for the provider.
		 */
		Result<std::optional<SyncResult>> (*sync)(const SyncRequest& request){ nullptr };
		/**
		 * @brief Writes anpcx.lock; null when unsupported.
		 *
		 * @param request What to lock.
		 * @return The lockfile; empty when there is nothing to lock.
		 */
		Result<std::optional<LockResult>> (*lock)(const LockRequest& request){ nullptr };
		/**
		 * @brief Says what depends on what, as the provider resolves it; null when unsupported.
		 *
		 * @param request What to resolve.
		 * @return The graph; empty when there is nothing for the provider.
		 */
		Result<std::optional<DependencyGraph>> (*graph)(const SyncRequest& request){ nullptr };
		/**
		 * @brief Asks whether the external tool is installed.
		 *
		 * @return Whether it is.
		 */
		bool (*isAvailable)(){ nullptr };
		/**
		 * @brief Asks whether this provider wrote a lockfile; null when it writes none.
		 *
		 * @param text The file contents.
		 * @return Whether it did.
		 */
		bool (*ownsLockfile)(std::string_view text){ nullptr };
		/**
		 * @brief Runs the package manager's own command, `anpcx <id> ...`; null when it has no program.
		 *
		 * @param settings The provider's table in anpcx.toml; its `env` applies here as to everything anpcx runs.
		 * @param arguments Passed on as written.
		 * @return The tool's exit code.
		 */
		Result<int> (*tool)(const ProviderSettings& settings, std::span<const std::string> arguments){ nullptr };
	};

	/**
	 * @brief What a type needs to be registered as a provider.
	 */
	template <class T>
	concept PackageProvider = requires(const PrepareRequest& request) {
		{ T::Descriptor() } -> std::same_as<ProviderDescriptor>;
		{ T::Prepare(request) } -> std::same_as<Result<PackageEnvironment>>;
		{ T::IsAvailable() } -> std::same_as<bool>;
	};

	/**
	 * @brief A provider that installs without a build.
	 */
	template <class T>
	concept SynchronizableProvider = PackageProvider<T> && requires(const SyncRequest& request) {
		{ T::Sync(request) } -> std::same_as<Result<std::optional<SyncResult>>>;
	};

	/**
	 * @brief A provider that writes a lockfile.
	 */
	template <class T>
	concept LockableProvider = PackageProvider<T> && requires(const LockRequest& request) {
		{ T::Lock(request) } -> std::same_as<Result<std::optional<LockResult>>>;
	};

	/**
	 * @brief A provider that can show its dependency graph.
	 */
	template <class T>
	concept GraphProvider = PackageProvider<T> && requires(const SyncRequest& request) {
		{ T::Graph(request) } -> std::same_as<Result<std::optional<DependencyGraph>>>;
	};

	/**
	 * @brief Makes the registry entry of a provider. The operations it implements are what it supports.
	 *
	 * @return The entry.
	 */
	template <PackageProvider T> [[nodiscard]] consteval ProviderEntry RegisterProvider()
	{
		ProviderEntry entry{ .descriptor = T::Descriptor(), .prepare = &T::Prepare, .isAvailable = &T::IsAvailable };
		if constexpr (SynchronizableProvider<T>)
		{
			entry.sync = &T::Sync;
		}
		if constexpr (LockableProvider<T>)
		{
			entry.lock = &T::Lock;
		}
		if constexpr (requires(std::string_view text) { T::OwnsLockfile(text); })
		{
			entry.ownsLockfile = &T::OwnsLockfile;
		}
		if constexpr (requires(const ProviderSettings& settings, std::span<const std::string> arguments) {
			              T::Tool(settings, arguments);
		              })
		{
			entry.tool = &T::Tool;
		}
		if constexpr (GraphProvider<T>)
		{
			entry.graph = &T::Graph;
		}
		return entry;
	}
}
