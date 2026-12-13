FROM fedora:42@sha256:99e203b80b1c3d8f7e161ec10a68fd02b081ef83a3963553e513c82846b97814
RUN dnf install -y --setopt=install_weak_deps=False \
    cmake make ninja-build ccache git python3 python3-pytest gcc-c++ clang gtest-devel json-devel tomlplusplus-devel meson pkgconf-pkg-config
RUN useradd -m tester
USER tester
