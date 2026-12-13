import os

from conan import ConanFile
from conan.tools.cmake import CMake, CMakeDeps, CMakeToolchain, cmake_layout
from conan.tools.files import copy


class AnpcxConan(ConanFile):
    name = "anpcx"
    version = "0.2.0"
    package_type = "application"

    license = "MIT"
    description = "Zero-migration driver for C and C++ builds."
    topics = ("cpp", "build", "cli")

    settings = "os", "arch", "compiler", "build_type"

    exports_sources = ("LICENSE", "THIRD_PARTY_NOTICES.txt", "CMakeLists.txt", "CMakePresets.json", "cmake/*", "src/*")

    def layout(self):
        cmake_layout(self)

    def requirements(self):
        self.requires("nlohmann_json/3.12.0")
        self.requires("tomlplusplus/3.4.0")

    def generate(self):
        toolchain = CMakeToolchain(self)
        toolchain.variables["ANPCX_BUILD_TESTS"] = False
        toolchain.variables["ANPCX_BUILD_BENCHMARKS"] = False
        toolchain.generate()

        dependencies = CMakeDeps(self)
        dependencies.generate()

    def build(self):
        cmake = CMake(self)
        cmake.configure()
        cmake.build()

    def package(self):
        cmake = CMake(self)
        cmake.install()
        # Where Conan looks for them.
        for name in ("LICENSE", "THIRD_PARTY_NOTICES.txt"):
            copy(self, name, self.source_folder, os.path.join(self.package_folder, "licenses"))
