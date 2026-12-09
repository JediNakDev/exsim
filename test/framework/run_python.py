"""Runs the Python integration tests and reports them like test/main.cpp.

  python3 test/framework/run_python.py [FILTER]

A test's name is "<file without _tests.py>.<method without test_>", so
test_restart_is_empty in exsim_exchanged_tests.py is
"exsim_exchanged.restart_is_empty". FILTER keeps the tests whose name
contains it. Exit status: 0 when nothing failed, 1 on a failure, 2 when the
filter matched nothing. unittest's own runner prints a different format,
which is why this file exists.
"""
from pathlib import Path
import sys
import textwrap
import time
import unittest

SUITE = Path(__file__).resolve().parents[1] / "integration"


def cases(suite):
    for item in suite:
        if isinstance(item, unittest.TestSuite):
            yield from cases(item)
        else:
            yield item


def main(filter_text):
    loaded = unittest.defaultTestLoader.discover(str(SUITE), pattern="*_tests.py", top_level_dir=str(SUITE))
    run, skipped, failed = 0, 0, []
    for case in cases(loaded):
        name = (type(case).__module__.removesuffix("_tests") + "."
                + case._testMethodName.removeprefix("test_"))
        if filter_text not in name:
            continue
        run += 1
        print(f"  {name} ... ", end="", flush=True)
        result = unittest.TestResult()
        start = time.monotonic()
        case.run(result)
        ms = (time.monotonic() - start) * 1000
        problems = result.errors + result.failures
        if problems:
            failed.append(name)
            for _, trace in problems:
                print("\n" + textwrap.indent(trace.rstrip(), "    "), end="")
            print(f"\n  FAILED {name}")
        elif result.skipped:
            skipped += 1
            print(f"skipped ({result.skipped[0][1]})")
        else:
            print(f"ok ({ms:.2f} ms)")
    if run == 0:
        print(f"No tests matched filter: {filter_text}", file=sys.stderr)
        return 2
    summary = f"\n{run - len(failed) - skipped}/{run} tests passed"
    print(summary + (f", {skipped} skipped" if skipped else ""))
    for name in failed:
        print(f"  FAILED: {name}")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1] if len(sys.argv) > 1 else ""))
