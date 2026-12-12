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
	 * @brief A CMake preset file that sets a toolchain itself.
	 */
	struct PresetToolchain
	{
		std::string file;                    /**< the preset file that sets toolchains */
		std::vector<std::string> references; /**< the toolchain files it names; empty when unreadable */
	};

	/**
	 * @brief What a CMake toolchain must be composed with.
	 */
	struct ToolchainRequest
	{
		std::filesystem::path user; /**< the user's own toolchain file */
		std::string preset;         /**< empty without one */
		std::vector<PresetToolchain> presets;
	};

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
		case IntegrationKind::Toolchain: break;
		}
		return ToolchainRequest{};
	}

	/**
	 * @brief What a provider is asked to resolve.
	 */
	struct PrepareRequest
	{
		DependencySource source;
		std::filesystem::path directory; /**< anpcx's own files for this resolution */
		std::filesystem::path output;    /**< generated files, when the environment cannot be shared */
		std::filesystem::path lockfile;  /**< anpcx.lock */
		BuildType buildType{ BuildType::Release };
		CppStandard standard{ CppStandard::Unspecified };
		IntegrationRequest integration;
		SelectionMode selection{ SelectionMode::Automatic };
		LockWrite lockWrite{ LockWrite::Keep };
		LockPolicy lockPolicy{ LockPolicy::Update };
		NetworkPolicy network{ NetworkPolicy::Online };
		ReusePolicy reuse{ ReusePolicy::Reuse };
	};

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

	/**
	 * @brief Refuses a preset whose own toolchain would replace a provider's.
	 *
	 * @param request The integration asked for.
	 * @param own File name of the provider's toolchain; a preset naming it is fine.
	 * @param needs What needs it, for the message.
	 * @return An error naming the preset file.
	 */
	[[nodiscard]] inline Result<>
	RejectPresetToolchain(const IntegrationRequest& request, const std::string_view own, const std::string_view needs)
	{
		const auto* const toolchain = std::get_if<ToolchainRequest>(&request);
		if (toolchain == nullptr)
		{
			return {};
		}
		for (const auto& preset : toolchain->presets)
		{
			const auto isOwn = [&](const std::string& file) { return file.contains(own); };
			if (std::ranges::none_of(preset.references, isOwn))
			{
				return Fail(preset.file + " sets a toolchain and the " + std::string{ needs } + "; pass yours with -DCMAKE_TOOLCHAIN_FILE=<file> so that both apply");
			}
		}
		return {};
	}
}
