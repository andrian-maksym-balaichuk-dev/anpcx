#pragma once

#include <config/Manifest.h>
#include <integration/Kind.h>
#include <model/Configuration.h>
#include <package/Environment.h>
#include <package/Policy.h>
#include <package/Requirement.h>

#include <algorithm>
#include <filesystem>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace anpcx
{
	/**
	 * @brief The provider's own manifest, such as a conanfile; it is authoritative.
	 */
	struct NativeManifest
	{
		std::filesystem::path file;
	};

	/**
	 * @brief Dependencies declared to anpcx, from anpcx.toml or a single file.
	 */
	struct DeclaredRequirements
	{
		std::vector<Requirement> packages;
	};

	/**
	 * @brief Where the dependencies of a request come from.
	 */
	using DependencySource = std::variant<DeclaredRequirements, NativeManifest>;


	/**
	 * @brief A Meson machine file is wanted.
	 */
	struct MachineFileRequest
	{};

	/**
	 * @brief Compiler and linker flags are wanted.
	 */
	struct CompilerFlagsRequest
	{
		Language language{ Language::Cxx };
	};

	/**
	 * @brief The format a build system consumes, in the order of IntegrationKind.
	 */
	using IntegrationRequest = std::variant<ToolchainRequest, MachineFileRequest, CompilerFlagsRequest>;

	// KindOf relies on the two lists keeping the same order.
	static_assert(std::is_same_v<std::variant_alternative_t<static_cast<std::size_t>(IntegrationKind::Toolchain), IntegrationRequest>, ToolchainRequest>);
	static_assert(std::is_same_v<std::variant_alternative_t<static_cast<std::size_t>(IntegrationKind::MachineFile), IntegrationRequest>, MachineFileRequest>);
	static_assert(std::is_same_v<std::variant_alternative_t<static_cast<std::size_t>(IntegrationKind::CompilerFlags), IntegrationRequest>, CompilerFlagsRequest>);

	/**
	 * @brief The format a request asks for.
	 *
	 * @param request The request.
	 * @return Its kind.
	 */
	[[nodiscard]] inline IntegrationKind KindOf(const IntegrationRequest& request)
	{
		return static_cast<IntegrationKind>(request.index());
	}

	/**
	 * @brief A request with nothing to compose, for commands that run no build system.
	 *
	 * @param kind The format.
	 * @return The request.
	 */
	[[nodiscard]] inline IntegrationRequest DefaultIntegration(const IntegrationKind kind)
	{
		switch (kind)
		{
		case IntegrationKind::MachineFile: return MachineFileRequest{};
		case IntegrationKind::CompilerFlags: return CompilerFlagsRequest{};
		case IntegrationKind::Toolchain:
		case IntegrationKind::None: break;
		}
		return ToolchainRequest{};
	}

	/**
	 * @brief What a provider is asked to resolve.
	 */
	struct PrepareRequest
	{
		DependencySource source;
		ProviderSettings settings = ProviderSettings::object(); /**< the provider's own table in anpcx.toml */
		std::filesystem::path root;                             /**< what relative paths in those settings start from */
		std::filesystem::path buildDirectory; /**< where the build system will configure; empty when it has none */
		std::filesystem::path directory;      /**< anpcx's own files for this resolution */
		std::filesystem::path output;         /**< generated files, when the environment cannot be shared */
		std::filesystem::path lockfile;       /**< anpcx.lock */
		BuildType buildType{ BuildType::Release };
		CppStandard standard{ CppStandard::Unspecified };
		IntegrationRequest integration;
		SelectionMode selection{ SelectionMode::Automatic };
		LockWrite lockWrite{ LockWrite::Keep };
		LockPolicy lockPolicy{ LockPolicy::Update };
		NetworkPolicy network{ NetworkPolicy::Online };
		ReusePolicy reuse{ ReusePolicy::Reuse };
		ResolutionMode resolution{ ResolutionMode::Unspecified };
	};

	/**
	 * @brief What `exact` resolution demands, the same for every provider.
	 *
	 * @param request What is asked for.
	 * @return An error for a dependency that leaves a choice, or for a manifest anpcx does not read.
	 */
	[[nodiscard]] inline Result<> CheckResolution(const PrepareRequest& request)
	{
		if (request.resolution != ResolutionMode::Exact)
		{
			return {};
		}
		const auto* const declared = std::get_if<DeclaredRequirements>(&request.source);
		if (declared == nullptr)
		{
			return Fail("exact resolution applies to anpcx.toml and single files, not to a manifest of your own", ErrorKind::Usage);
		}
		for (const auto& [name, version] : declared->packages)
		{
			if (IsRange(version))
			{
				std::string message{ "exact resolution needs a version for " };
				message.append(name).append(": anpcx add ").append(name).append("@<version>");
				return Fail(message, ErrorKind::Usage);
			}
		}
		return {};
	}

	/**
	 * @brief `sync` asks for exactly what a build would.
	 */
	using SyncRequest = PrepareRequest;

	/**
	 * @brief What `lock` and `update` ask for.
	 */
	struct LockRequest
	{
		PrepareRequest prepare;
		PinPolicy pins{ PinPolicy::Keep };
	};
}
