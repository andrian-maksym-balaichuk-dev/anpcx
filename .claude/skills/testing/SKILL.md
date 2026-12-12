---
name: testing
description: Use when adding, changing or debugging tests in this repo.
---

# Testing

- Files are `tests/<Unit>Test.cpp`. Name tests `GivenXWhenYThenZ`, one behaviour each.
- Split every test body with `// Given`, `// When`, `// Then` comments.
- Reuse the fixtures in `tests/support/TestSupport.h`; use `TEST_P` for tables of inputs.
- Line and function coverage stay at 100%: `cmake --workflow --preset coverage` (Clang).
- Check type properties (copyable, `noexcept`, deduced types) with `static_assert`.
- Cover the empty, boundary and failure cases, not only the normal one.
- Test through the public API, not `detail`.
- A bug fix starts with a test that fails without the fix.

## New test file
Name it `tests/<Unit>Test.cpp`. CMake picks it up and builds one binary per file.
