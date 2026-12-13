FROM ubuntu:24.04@sha256:168a88cc61bdd95c8f871e3903d4e0a525e340c2b28a70dadd6d1503ecc7c391
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates cmake make ninja-build ccache git python3 python3-pytest gcc g++ g++-14 clang-19 libgtest-dev nlohmann-json3-dev libtomlplusplus-dev meson pkg-config
RUN useradd -m tester
USER tester
