FROM debian:trixie-slim@sha256:8aa5a7bf5a1955bddbe7d74fcdd0b91ab30e74362a8b73af672b0481b35b44a0
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
    ca-certificates curl openssh-client cmake make ninja-build ccache git python3 python3-pytest g++-14 clang libgtest-dev nlohmann-json3-dev libtomlplusplus-dev meson pkg-config
RUN useradd -m tester
USER tester
