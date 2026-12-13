#pragma once

#include <build/System.h>
#include <integration/Kind.h>

namespace anpcx
{
	/**
	 * @brief Compiles one C or C++ file without a build system; packages come from its metadata and `--with`.
	 */
	struct DirectSystem
	{
		/**
		 * @copydoc SystemEntry::descriptor
		 */
		[[nodiscard]] static consteval SystemDescriptor Descriptor()
		{
			SystemDescriptor descriptor;
			descriptor.id = { "direct" };
			descriptor.name = "direct compilation";
			descriptor.support = { .linuxHost = SupportLevel::Full, .macOS = SupportLevel::Full, .windows = SupportLevel::Partial };
			descriptor.consumes = IntegrationKind::CompilerFlags;
			descriptor.traits = { SystemTrait::SingleFile };
			return descriptor;
		}
		/**
		 * @copydoc SystemEntry::build
		 */
		[[nodiscard]] static Result<BuildResult> Build(const BuildRequest& request);
	};
}
