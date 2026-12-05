"""Windows peak working set and peak commit of the FastWY child process."""
import argparse
import csv
import ctypes
import hashlib
import subprocess
from ctypes import wintypes
from pathlib import Path


class ProcessMemoryCounters(ctypes.Structure):
    _fields_ = [
        ("cb", wintypes.DWORD), ("PageFaultCount", wintypes.DWORD),
        *[(name, ctypes.c_size_t) for name in (
            "PeakWorkingSetSize", "WorkingSetSize", "QuotaPeakPagedPoolUsage",
            "QuotaPagedPoolUsage", "QuotaPeakNonPagedPoolUsage",
            "QuotaNonPagedPoolUsage", "PagefileUsage", "PeakPagefileUsage")],
    ]


def memory_peaks(process):
    read = ctypes.WinDLL("psapi", use_last_error=True).GetProcessMemoryInfo
    read.argtypes = [wintypes.HANDLE, ctypes.POINTER(ProcessMemoryCounters), wintypes.DWORD]
    read.restype = wintypes.BOOL
    counters = ProcessMemoryCounters()
    counters.cb = ctypes.sizeof(counters)
    if not read(int(process._handle), ctypes.byref(counters), counters.cb):
        raise ctypes.WinError(ctypes.get_last_error())
    if not counters.PeakWorkingSetSize or not counters.PeakPagefileUsage:
        raise ValueError("Missing process high-water mark")
    return counters.PeakWorkingSetSize, counters.PeakPagefileUsage


def sha256(path):
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=Path)
    parser.add_argument("out", type=Path)
    args = parser.parse_args()
    args.out.mkdir()
    exe = args.project / "build-release" / "fastwy.exe"
    with (args.out / "memory.csv").open("x", newline="") as log:
        writer = csv.writer(log)
        writer.writerow(["dataset", "pair", "miner", "peak_ws_bytes", "peak_commit_bytes", "sha256"])
        for folder in ("trial-1000/tic-tac-toe", "trial-repeated-1000/tic-tac-toe-repeated", "trial-1000/mushroom"):
            inputs = args.project / folder
            expected = sha256(inputs / "closed-1.tsv")
            for pair in range(1, 4):
                order = ("closed", "patricia") if pair % 2 else ("patricia", "closed")
                for miner in order:
                    flags = ["--patricia"] if miner == "patricia" else []
                    output = args.out / "current.tsv"
                    with output.open("wb") as stream:
                        with subprocess.Popen([exe, *flags, inputs/"items.csv", inputs/"labels.csv",
                                               "1000", "42"], stdout=stream) as process:
                            if process.wait():
                                raise RuntimeError("FastWY failed")
                            peaks = memory_peaks(process)
                    signature = sha256(output)
                    if signature != expected:
                        raise RuntimeError("Output differs from the time study")
                    output.unlink()
                    writer.writerow([inputs.name, pair, miner, *peaks, signature])
                    log.flush()
                print(inputs.name, pair, flush=True)


if __name__ == "__main__":
    main()
