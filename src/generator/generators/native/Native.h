#pragma once

#include <generator/Generator.h>

#include <array>

namespace anpcx
{
	/**
	 * @brief A generator of one platform's own tools, built through the build system.
	 *
	 * @param id Its identifier.
	 * @param name What CMake calls it.
	 * @param program The tool it needs.
	 * @return The descriptor.
	 */
	template <std::size_t N>
	[[nodiscard]] constexpr GeneratorDescriptor
	DescribeNative(const std::string_view id, const std::string_view name, const std::array<std::string_view, N>& program)
	{
		GeneratorDescriptor descriptor;
		descriptor.id = { id };
		descriptor.name = name;
		descriptor.support = { .linuxHost = SupportLevel::Unsupported, .macOS = SupportLevel::Unsupported, .windows = SupportLevel::Delegated };
		descriptor.executables = program;
		return descriptor;
	}

	/**
	 * @brief Xcode projects, built by xcodebuild; needs a full Xcode.
	 */
	struct XcodeGenerator
	{
		/**
		 * @copydoc GeneratorEntry::descriptor
		 */
		[[nodiscard]] static consteval GeneratorDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "xcodebuild" };
			auto descriptor = DescribeNative("xcode", "Xcode", Executables);
			descriptor.support = { .linuxHost = SupportLevel::Unsupported, .macOS = SupportLevel::Delegated, .windows = SupportLevel::Unsupported };
			descriptor.traits = { GeneratorTrait::MultiConfiguration };
			return descriptor;
		}
	};

	/**
	 * @brief Visual Studio solutions, built by MSBuild.
	 */
	struct VisualStudioGenerator
	{
		/**
		 * @copydoc GeneratorEntry::descriptor
		 */
		[[nodiscard]] static consteval GeneratorDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "msbuild" };
			auto descriptor = DescribeNative("visual-studio", "Visual Studio 17 2022", Executables);
			descriptor.traits = { GeneratorTrait::MultiConfiguration };
			return descriptor;
		}
	};

	/**
	 * @brief NMake Makefiles.
	 */
	struct NMakeGenerator
	{
		/**
		 * @copydoc GeneratorEntry::descriptor
		 */
		[[nodiscard]] static consteval GeneratorDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "nmake" };
			return DescribeNative("nmake", "NMake Makefiles", Executables);
		}
	};

	/**
	 * @brief MinGW Makefiles.
	 */
	struct MinGwGenerator
	{
		/**
		 * @copydoc GeneratorEntry::descriptor
		 */
		[[nodiscard]] static consteval GeneratorDescriptor Descriptor()
		{
			static constexpr std::array<std::string_view, 1> Executables{ "mingw32-make" };
			return DescribeNative("mingw", "MinGW Makefiles", Executables);
		}
	};
}
