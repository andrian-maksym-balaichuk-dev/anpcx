"""Self-check of the arithmetic benchmarks/run.py reports."""
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "benchmarks"))
import run  # noqa: E402


def samples(*times):
    return [{"ms": t, "exit": 0, "peak_rss_kib": 1} for t in times]


fast, slow = samples(*[4.0 + i / 100 for i in range(50)]), samples(*[5.0 + i / 100 for i in range(50)])
assert run.compare(slow, fast)["verdict"] == "slower"
assert run.compare(fast, slow)["verdict"] == "faster"
assert run.compare(fast, fast)["verdict"] == "same"
assert run.compare(samples(1.0), []) is None
assert run.summarise(fast)["p95_ms"] == 4.47
