"""Повтор четырёхрежимного эксперимента FastWY и проверка вывода."""

import argparse
import csv
import hashlib
import os
from pathlib import Path
import subprocess
import sys
import time

ROOT = Path(__file__).resolve().parent
sys.path.insert(0, str(ROOT / "FastWY-Patricia"))
from measure_peak_memory import memory_peaks

CASES = {"breast-recurrence": 100, "wisconsin": 1000, "bank": 100, "tic-958": 100}
MODES = {"base": [], "hash": ["--hash"], "trie": ["--patricia-map"], "direct": ["--patricia"]}
SEEDS = (42, 314159, 2026)


def expected_hashes():
    expected = {}
    with (ROOT / "results/direct_runs.csv").open(newline="", encoding="utf-8") as file:
        for row in csv.DictReader(file):
            key = row["dataset"], int(row["permutations"]), int(row["seed"])
            digest = row["sha256"]
            if expected.setdefault(key, digest) != digest:
                raise ValueError(f"В журнале различаются контрольные суммы для {key}")
    return expected


def run(exe, dataset, mode, permutations, seed, profile):
    directory = ROOT / "datasets" / dataset
    flags = [*MODES[mode], "--profile" if profile else "--timings"]
    command = [exe, *flags, "items.csv", "labels.csv", str(permutations), str(seed)]
    start = time.perf_counter_ns()
    with subprocess.Popen(command, cwd=directory, stdout=subprocess.PIPE, stderr=subprocess.PIPE) as process:
        try:
            output, error = process.communicate(timeout=300)
        except subprocess.TimeoutExpired:
            process.kill()
            process.communicate()
            raise
        elapsed_ms = (time.perf_counter_ns() - start) / 1e6
        if process.returncode:
            raise RuntimeError(error.decode(errors="replace"))
        working, committed = memory_peaks(process) if os.name == "nt" else (None, None)
    stats = dict(line.split("=", 1) for line in error.decode().splitlines())
    return output, {"elapsed_ms": elapsed_ms, "peak_ws_bytes": working, "peak_commit_bytes": committed, **stats}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path, help="исполняемый файл FastWY")
    parser.add_argument("--out", required=True, type=Path, help="новая папка для результатов")
    parser.add_argument("--timing-blocks", default=20, type=int, help="измеряемые блоки полного времени на вход")
    parser.add_argument("--profile-blocks", default=12, type=int, help="измеряемые блоки профилирования на вход")
    args = parser.parse_args()
    if min(args.timing_blocks, args.profile_blocks) < 0 or not (args.timing_blocks or args.profile_blocks):
        parser.error("укажите хотя бы один измеряемый блок, без отрицательных значений")
    exe = args.exe.resolve(strict=True)
    args.out.mkdir()
    expected = expected_hashes()
    fields = ["series", "dataset", "permutations", "seed", "repeat", "method", "sha256", "elapsed_ms",
              "peak_ws_bytes", "peak_commit_bytes", "groups", "nodes", "index_bytes", "trie_group_build_ms",
              "prep_ms", "fastwy_ms", "expand_ms", "enumerate_excluding_expand_ms",
              "statistical_callbacks_ms", "calibration_closed", "final_closed", "permutation_evaluations"]
    with (args.out / "measurements.csv").open("x", encoding="utf-8", newline="") as log:
        writer = csv.DictWriter(log, fields)
        writer.writeheader()
        for dataset, permutations in CASES.items():
            for profile, count in ((False, args.timing_blocks), (True, args.profile_blocks)):
                if not count:
                    continue
                for block in range(count + 1):
                    seed = SEEDS[block % len(SEEDS)]
                    order = list(MODES)
                    offset = block % len(order)
                    order = order[offset:] + order[:offset]
                    if (block // len(order)) % 2:
                        order.reverse()
                    reference = None
                    records = []
                    for mode in order:
                        output, stats = run(exe, dataset, mode, permutations, seed, profile)
                        digest = hashlib.sha256(output).hexdigest()
                        if digest != expected[dataset, permutations, seed] or (
                                reference is not None and output != reference):
                            raise ValueError(f"Вывод отличается для {dataset}, {mode}, блок {block}")
                        reference = output
                        records.append(dict(series="profile" if profile else "timing", dataset=dataset,
                                            permutations=permutations, seed=seed, repeat=block,
                                            method=mode, sha256=digest, **stats))
                    writer.writerows(records)
                    log.flush()
                    if not profile and block == 0:
                        (args.out / f"{dataset}.tsv").write_bytes(reference)
                print(f"{dataset}: проверено блоков {count}, профилирование {profile}", flush=True)


if __name__ == "__main__":
    main()
