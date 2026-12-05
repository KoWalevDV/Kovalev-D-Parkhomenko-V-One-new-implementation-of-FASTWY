"""Парные замеры FastWY на исходных наборах статьи."""

import argparse
import csv
import hashlib
from pathlib import Path

import reproduce


CASES = ("mushroom", "tic-original", "tic-repeated")
SEED = 42
PERMUTATIONS = 1000
ORIGINAL_OUTPUT = {
    "mushroom": "5a713614ad726a097c93d4e4c4137efc03c9a01a63a140b70017f6029c977c40",
    "tic-original": "df9b21f95e47b31e1b7ed1194bfc860e41061fa20825e16be7a29f95c66f7eed",
    "tic-repeated": "03ae067ee43a0c568bd6d870dd23e98f9d1cb94d5bd18d00caf652102f23b008",
}


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--exe", required=True, type=Path, help="исполняемый файл FastWY")
    parser.add_argument("--out", required=True, type=Path, help="папка результатов")
    parser.add_argument("--dataset", choices=CASES, action="append", help="вход, можно указать несколько")
    parser.add_argument("--blocks", default=5, type=int, help="число измеряемых блоков после прогрева")
    args = parser.parse_args()
    if args.blocks < 1:
        parser.error("нужен хотя бы один измеряемый блок")
    exe = args.exe.resolve(strict=True)
    args.out.mkdir(parents=True, exist_ok=True)
    for dataset in args.dataset or CASES:
        # Один ряд на запуск. Нулевой блок служит прогревом.
        with (args.out / f"{dataset}.csv").open("x", encoding="utf-8", newline="") as log:
            baseline_output = None
            writer = None
            for block in range(args.blocks + 1):
                order = list(reproduce.MODES)
                offset = block % len(order)
                order = order[offset:] + order[:offset]
                if (block // len(order)) % 2:
                    order.reverse()
                records = []
                for position, mode in enumerate(order, 1):
                    output, stats = reproduce.run(exe, dataset, mode, PERMUTATIONS, SEED, False)
                    if baseline_output is None:
                        if hashlib.sha256(output).hexdigest() != ORIGINAL_OUTPUT[dataset]:
                            raise ValueError(f"{dataset}: вывод отличается от эталона исходной статьи")
                        baseline_output = output
                    if output != baseline_output:
                        raise ValueError(f"Расхождение результата: {dataset}, блок {block}, {mode}")
                    record = dict(dataset=dataset, permutations=PERMUTATIONS, seed=SEED, block=block,
                                  position=position, mode=mode, sha256=hashlib.sha256(output).hexdigest(),
                                  **stats)
                    records.append(record)
                    print(f"{dataset} {block}/{args.blocks} {mode}: {stats['elapsed_ms'] / 1000:.3f} с",
                          flush=True)
                if writer is None:
                    columns = dict.fromkeys(key for record in records for key in record)
                    writer = csv.DictWriter(log, fieldnames=columns)
                    writer.writeheader()
                    (args.out / f"{dataset}.tsv").write_bytes(baseline_output)
                writer.writerows(records)
                log.flush()


if __name__ == "__main__":
    main()
