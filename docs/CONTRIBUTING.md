# Contributing

1. Branch from `main`.
2. Make one focused change, with a test.
3. Run the `debug`, `asan` and `tidy` presets (see [AGENTS.md](../AGENTS.md)); they need Python with
   pytest (`python3 -m pip install pytest`).
4. For process, cache or platform changes, also run the Linux matrix (`tools/validation/test_matrix.py`, needs
   Docker; logs in `out/test-results/`).
5. Open a pull request that says what changed and why. Performance claims need benchmark numbers.

## Supported hosts and where they are checked

| Host | Compiler | CI job | When |
|---|---|---|---|
| Linux x86-64 | GCC 14 | Essential (debug, release) | every pull request |
| Linux x86-64 | Clang 19 | Analysis (asan, tidy) | by hand |
| Linux arm64 | GCC 14 | Linux arm64 | by hand |
| Linux, 4 distributions | GCC, Clang | Linux distributions | by hand |
| macOS arm64, x86-64 | Apple Clang | macOS | by hand |
| Windows x86-64 | cl, clang-cl | Windows | by hand |
| Windows arm64 | cl | Windows | by hand |

A release needs every row to pass on its commit. A job that did not run is not evidence: [STATUS.md](STATUS.md)
keeps such a host as unverified. The CI runs do not include the tests marked `network`, which use real Conan and
vcpkg.

## Releasing

1. Set the version in `CMakeLists.txt` and `conanfile.py`, and write its section in [CHANGELOG.md](CHANGELOG.md). That section
   becomes the description of the release.
2. Run the whole CI workflow on `main`. The release workflow tries each program but does not run the tests.
3. Tag that commit and start the release from the tag, in the Actions tab or with:

```bash
git tag v0.1.0 && git push origin main v0.1.0
gh workflow run Release --ref v0.1.0                  # all platforms; leave one out with -f macos_x64=false
```

It creates the branch `release/0.1.0` and a draft release with the archives. Read the draft, then publish it on GitHub.
`-f draft=false` publishes at once.
