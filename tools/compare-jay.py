#!/usr/bin/env python3
"""Compare offline Panther Lake shader estimates with the pre-0028 perf path."""

import argparse
import csv
import os
import subprocess
from collections import defaultdict
from itertools import product


def compile_suite(command, baseline):
    # Jay reads its debug settings once per process.
    env = os.environ.copy()
    for name in ("JAY_DEBUG", "INTEL_DEBUG", "INTEL_SIMD_DEBUG", "INTEL_SHADER_TUNE",
                 "INTEL_THREADS_PER_EU_SET", "INTEL_THREADS_PER_EU_MIN",
                 "INTEL_THREADS_PER_EU_SRCHASH", "NIR_DEBUG"):
        env.pop(name, None)
    if baseline:
        env["JAY_DEBUG"] = "noxe3opt"
    data = subprocess.check_output(command, env=env, text=True)
    results = {}
    for row in csv.DictReader(data.splitlines()):
        key = row["kernel"], int(row["width"]), int(row["count"])
        if key in results or int(row["cycles"]) <= 0:
            raise SystemExit(f"Duplicate or invalid workload {key}")
        results[key] = row
    return results


def compare(command, sizes):
    base = compile_suite(command, True)
    perf = compile_suite(command, False)
    kernels = ("weighted", "depth", "blur", "lights", "chase", "hash")
    expected = set(product(kernels, (16, 32), sizes))
    if base.keys() != expected or perf.keys() != expected:
        raise SystemExit("Incomplete Xe3 workload set")

    totals = defaultdict(lambda: [0, 0])
    improved = tied = 0
    for key, before in base.items():
        after = perf[key]
        for field in ("spills", "fills", "sends"):
            if int(after[field]) > int(before[field]):
                raise SystemExit(f"More {field} in {key}")
        if int(after["threads"]) < int(before["threads"]):
            raise SystemExit(f"Lower thread capacity in {key}")
        a, b = int(before["cycles"]), int(after["cycles"])
        improved += b < a
        tied += b == a
        if b > a:
            print(f"Regression in {key} from {a} to {b} cycles")
        for name in (key[0], "total"):
            totals[name][0] += a
            totals[name][1] += b

    print(f"Static cycle estimates for {len(base)} synthetic kernels")
    print("kernel      base   candidate    change")
    for name in (*kernels, "total"):
        a, b = totals[name]
        print(f"{name:9} {a:6} {b:11} {b / a - 1:+9.2%}")
    print(f"{improved} improved, {tied} tied, {len(base) - improved - tied} regressed")
    if totals["total"][1] >= totals["total"][0]:
        raise SystemExit("No overall reduction in modeled cycles")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("executable", help="path to Mesa's jay_xe3_workloads")
    args = parser.parse_args()
    compare([args.executable], (2, 4, 8, 12, 16, 24, 32))
    compare([args.executable, "--extended"],
            (3, 5, 7, 9, 11, 14, 17, 19, 21, 25, 30, 36, 42, 48))
