---
name: verify
description: Use before reporting a code or build change in this repo as done.
---

# Verify

Run all, and report any that fail or were skipped:

```bash
for p in debug asan tidy; do
  (
    # Homebrew LLVM 21 can hang at startup under ASan on macOS.
    if [ $p = asan ] && [ "$(uname)" = Darwin ]; then export CXX=/usr/bin/clang++; unset CXXFLAGS LDFLAGS; fi
    cmake --fresh --preset $p && cmake --build --preset $p && ctest --preset $p
  ) || echo "FAILED: $p"
done
git ls-files --cached --others --exclude-standard '*.h' '*.cpp' | while read -r f; do [ -f "$f" ] && echo "$f"; done | xargs clang-format --dry-run --Werror
```

For packaging changes, also run `conan create . --build=missing`.
