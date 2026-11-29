#!/usr/bin/env python3
"""Static Real-Time Safety Gate for packages/core-cpp/{include,src}/formant/dsp.

Fails with exit code 1 if non-real-time-safe constructs (mutexes, locks,
shared_ptr, threads, dynamic containers/allocations, iostream/stdio) appear
inside the DSP module.
"""

from pathlib import Path
import re
import sys

ROOT = Path(__file__).resolve().parents[2]
DSP_PATHS = [
    ROOT / "packages/core-cpp/include/formant/dsp",
    ROOT / "packages/core-cpp/src/dsp",
]

FORBIDDEN_PATTERNS = [
    (r"#include\s*<mutex>", "std::mutex header forbidden in DSP"),
    (r"#include\s*<shared_mutex>", "std::shared_mutex header forbidden in DSP"),
    (r"#include\s*<condition_variable>", "condition_variable forbidden in DSP"),
    (r"#include\s*<thread>", "std::thread forbidden in DSP"),
    (r"#include\s*<iostream>", "iostream forbidden in DSP"),
    (r"\bstd::mutex\b", "std::mutex forbidden in DSP"),
    (r"\bstd::lock_guard\b", "std::lock_guard forbidden in DSP"),
    (r"\bstd::unique_lock\b", "std::unique_lock forbidden in DSP"),
    (r"\bstd::shared_ptr\b", "std::shared_ptr forbidden in DSP (use pre-allocated triple buffer)"),
    (r"\bmalloc\s*\(", "malloc forbidden in DSP"),
    (r"\bfree\s*\(", "free forbidden in DSP"),
    (r"\bprintf\s*\(", "printf forbidden in DSP"),
]

def main() -> int:
    violations = []
    for base in DSP_PATHS:
        if not base.exists():
            continue
        for file_path in sorted(base.rglob("*")):
            if file_path.suffix not in {".hpp", ".h", ".cpp", ".cc"}:
                continue
            text = file_path.read_text(encoding="utf-8")
            for idx, line in enumerate(text.splitlines(), start=1):
                stripped = line.strip()
                if stripped.startswith("//"):
                    continue
                for pat, msg in FORBIDDEN_PATTERNS:
                    if re.search(pat, line):
                        violations.append(f"{file_path.relative_to(ROOT)}:{idx}: {msg} -> {stripped}")

    if violations:
        print("[FAIL] RT-Safety gate detected violations:", file=sys.stderr)
        for v in violations:
            print("  " + v, file=sys.stderr)
        return 1

    print("[PASS] Zero forbidden non-RT symbols in dsp module.")
    return 0

if __name__ == "__main__":
    sys.exit(main())
