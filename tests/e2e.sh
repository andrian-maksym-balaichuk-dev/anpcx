#!/bin/bash
# End-to-end tests against the real cmake/compiler. Network-free; Conan is covered by e2e_conan.sh.
set -u
Anpcx=$1
T=$(mktemp -d "${TMPDIR:-/tmp}/anpcx e2e.XXXXXX") # the space is deliberate
T=$(cd "$T" && pwd -P)
trap 'chmod -R u+w "$T"; rm -rf "$T"' EXIT
export ANPCX_CACHE_DIR="$T/cache" CCACHE_DIR="$T/ccache"
unset CMAKE_GENERATOR CMAKE_C_COMPILER_LAUNCHER CMAKE_CXX_COMPILER_LAUNCHER CXXFLAGS CFLAGS
failures=0
check() { # description, command...
  local what=$1; shift
  if ! "$@" >"$T/out" 2>&1; then echo "FAIL: $what"; sed 's/^/    /' "$T/out"; failures=$((failures+1)); fi
}
has() { grep -qF -- "$1" "$T/last"; }
anpcxrun() { "$Anpcx" "$@" >"$T/last" 2>&1; local rc=$?; cat "$T/last"; return $rc; }
expect() { local rc=$1; shift; "$Anpcx" "$@" >"$T/last" 2>&1; local got=$?; cat "$T/last"; [ $got = "$rc" ]; }

# existing CMake project: nested, with static, shared and header-only libraries and a test
P="$T/repo"; mkdir -p "$P/lib" "$P/include"
cat > "$P/CMakeLists.txt" <<'X'
cmake_minimum_required(VERSION 3.20)
project(demo C CXX)
add_subdirectory(lib)
add_library(hdr INTERFACE)
target_include_directories(hdr INTERFACE include)
add_executable(app main.cpp)
target_link_libraries(app PRIVATE st sh hdr)
enable_testing()
add_test(NAME app COMMAND app)
X
printf 'add_library(st STATIC st.c)\nadd_library(sh SHARED sh.cpp)\n' > "$P/lib/CMakeLists.txt"
echo 'int st(void) { return 1; }' > "$P/lib/st.c"
echo 'int sh() { return 2; }' > "$P/lib/sh.cpp"
echo 'inline int hdr() { return 3; }' > "$P/include/h.hpp"
cat > "$P/main.cpp" <<'X'
#include <cstdio>
#include "h.hpp"
extern "C" int st(void);
int sh();
int main() { std::printf("sum=%d\n", st() + sh() + hdr()); }
X
(cd "$P" && git init -q && git add . && git -c user.name=t -c user.email=t@example.invalid commit -qm i)
cd "$P/lib" || exit 1
check "cold build from a subdirectory finds the root" anpcxrun build
check "configured" has "(configure "
cd "$P" || exit 1
check "no-op build" anpcxrun build
check "no-op skips configure" has "configure skipped"
command -v ninja >/dev/null && check "no-op rebuilds nothing" has "0 steps"
check "run" anpcxrun run
check "program output" has "sum=6"
check "build one target" anpcxrun build --target st -j 2
check "unknown target exits 1" expect 1 build --target nope
check "stdout is only the program's" test "$("$Anpcx" run 2>/dev/null)" = "sum=6"
check "test" anpcxrun test
check "git tree stays clean" test -z "$(git status --porcelain)"
sed -i.bak 's/return 3/return 4/' include/h.hpp; rm include/h.hpp.bak
check "header edit is picked up" anpcxrun run
check "new output" has "sum=7"
echo 'target_compile_definitions(app PRIVATE EXTRA=100)' >> CMakeLists.txt
sed -i.bak 's/+ hdr()/+ hdr() + EXTRA/' main.cpp; rm main.cpp.bak
check "CMakeLists edit is picked up" test "$("$Anpcx" run 2>/dev/null)" = "sum=107"
git checkout -q .
check "CXXFLAGS change reconfigures" env CXXFLAGS=-DFOO "$Anpcx" build
check "flag reached the cache" grep -q 'CMAKE_CXX_FLAGS:.*-DFOO' .anpcx/build/default/CMakeCache.txt
check "flag removal reconfigures" anpcxrun build
check "flag gone" bash -c '! grep -q "CMAKE_CXX_FLAGS:.*-DFOO" .anpcx/build/default/CMakeCache.txt'
if command -v ccache >/dev/null; then
  "$Anpcx" clean >/dev/null
  check "rebuild after clean" anpcxrun build
  check "served from ccache" has "ccache 3 hit / 0 miss"
fi
check "json is pure" bash -c '"$1" build --json 2>/dev/null | python3 -I -c "import json,sys; json.load(sys.stdin)"' _ "$Anpcx"
check "concurrent builds" bash -c '"$1" clean >/dev/null; "$1" build & a=$!; "$1" build & b=$!; wait $a && wait $b' _ "$Anpcx"
check "profile" anpcxrun profile build
check "inspect" anpcxrun inspect --json
check "inspect finds cmake" has '"kind": "cmake"'

# a user's own build directory is used, never wiped
check "user configures" cmake -S . -B "$T/mine" -DMINE=keep
check "anpcx builds it" anpcxrun build --build-dir "$T/mine"
check "cache kept" grep -q '^MINE:.*=keep' "$T/mine/CMakeCache.txt"

# failures
echo 'int main() { return oops; }' > main.cpp
check "compile error exits 1" expect 1 build
git checkout -q .
check "unknown option exits 2" expect 2 build --nope
check "planned command exits 4" expect 4 tree
mkdir "$T/empty"; cd "$T/empty" || exit 1
check "no project exits 3" expect 3 build

# read-only source tree
cp -R "$P" "$T/ro"; rm -rf "$T/ro/.anpcx"; chmod -R a-w "$T/ro"; cd "$T/ro" || exit 1
check "read-only source" anpcxrun run
check "nothing written" test ! -e .anpcx

# anpcx.toml project and single files
cd "$T" || exit 1
check "init" anpcxrun init hello
cd hello || exit 1
check "init run" anpcxrun run
check "hello output" has "Hello from hello"
check "init refuses to overwrite" expect 3 init
printf '#include <cstdio>\n#include "v.h"\nint main(int c, char** v) { std::printf("%%d %%s\\n", V, c > 1 ? v[1] : "-"); return V; }\n' > "$T/one.cpp"
echo '#define V 0' > "$T/v.h"
cd "$T" || exit 1
check "single file" anpcxrun run one.cpp -- arg
check "single file output" has "0 arg"
check "single file cached" anpcxrun run one.cpp
echo '#define V 7' > v.h
check "local header edit rebuilds; exit code passes through" expect 7 run one.cpp
echo 'int main(void) { return 0; }' > c.c
check "single C file" anpcxrun run c.c

[ $failures = 0 ] && echo "all end-to-end tests passed"
exit $((failures > 0))
