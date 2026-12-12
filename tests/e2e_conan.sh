#!/bin/bash
# Real Conan provider test. Needs network and conan 2; uses a throwaway CONAN_HOME.
# usage: tests/e2e_conan.sh build/release/cx
set -eu
CX=$(cd "$(dirname "$1")" && pwd)/$(basename "$1")
T=$(mktemp -d "${TMPDIR:-/tmp}/cx-conan.XXXXXX"); T=$(cd "$T" && pwd -P)
trap 'rm -rf "$T"' EXIT
export CONAN_HOME="$T/conan" CX_CACHE_DIR="$T/cache" CCACHE_DIR="$T/ccache"
conan profile detect >/dev/null 2>&1
step() { echo "== $*"; }
reject() { if grep -q "$@" "$T/log"; then cat "$T/log"; echo "FAIL: unexpected output"; exit 1; fi; }
want() { grep -qF -- "$1" "$T/log" || { cat "$T/log"; echo "FAIL: missing '$1'"; exit 1; }; }
cx() { "$CX" "$@" >"$T/log" 2>&1 || { cat "$T/log"; echo "FAIL: cx $*"; exit 1; }; }

step "init, add, sync, run"
cd "$T"; cx init app; cd app
cx add fmt
printf '#include <fmt/core.h>\nint main() { fmt::print("fmt says {}\\n", 42); }\n' > src/main.cpp
cx sync; test -f cx.lock
cx run; want "fmt says 42"
step "unchanged project does not run conan again"
cx build; want "configure skipped"; reject "Install finished"
step "locked and offline"
cx sync --locked --offline
cx add zlib
if "$CX" sync --locked >"$T/log" 2>&1; then echo "FAIL: --locked accepted a new dependency"; exit 1; fi
cx remove zlib

step "single file with a dependency"
cd "$T"; cp app/src/main.cpp s.cpp
cx run s.cpp --with fmt; want "fmt says 42"
cx run s.cpp --with fmt --offline; want "fmt says 42"; reject -e "Install finished" -e "Configuring done"

step "existing Conan + CMake project"
mkdir ex; cd ex; git init -q
cp ../app/src/main.cpp main.cpp
printf '[requires]\nfmt/[*]\n' > conanfile.txt
cat > CMakeLists.txt <<'X'
cmake_minimum_required(VERSION 3.20)
project(ex CXX)
set(CMAKE_CXX_STANDARD 17)
find_package(fmt REQUIRED)
add_executable(ex main.cpp)
target_link_libraries(ex PRIVATE fmt::fmt)
X
git add . && git -c user.name=t -c user.email=t@example.invalid commit -qm i
cx sync
test -z "$(git status --porcelain)" || { git status --porcelain; echo "FAIL: sync left the tree dirty"; exit 1; }
cx run; want "fmt says 42"
test -z "$(git status --porcelain)" || { git status --porcelain; echo "FAIL: tree modified"; exit 1; }
echo "conan end-to-end passed"
