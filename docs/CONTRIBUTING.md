# Contributing

1. Branch from `main`.
2. Make one focused change, with a test.
3. Run the `debug`, `asan` and `tidy` presets (see [AGENTS.md](../AGENTS.md)); they need Python with
   pytest (`python3 -m pip install pytest`).
4. For process, cache or platform changes, also run the Linux matrix (`tools/validation/test_matrix.py`, needs
   Docker; logs in `out/test-results/`).
5. Open a pull request that says what changed and why. Performance claims need benchmark numbers.
