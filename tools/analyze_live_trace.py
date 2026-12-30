#!/usr/bin/env python3
"""Analyze [WDB_TRACE] flight-recorder entries from D:\\Games\\V0.20.0\\log.txt.

Run after a live test session to immediately pinpoint the exact frame, state,
abort reason, and change_action() caller address (LR) for both Clutch Claw
Uppercut and Heavenly Blade Dance.
"""
import sys
from pathlib import Path

LOG_PATH = Path(r"D:\Games\V0.20.0\log.txt")


def main() -> int:
    path = Path(sys.argv[1]) if len(sys.argv) > 1 else LOG_PATH
    if not path.exists():
        print(f"Log file not found: {path}")
        return 1
    lines = path.read_text(encoding="utf-8", errors="replace").splitlines()
    # Find last plugin load boundary so we only inspect the latest game session.
    start = 0
    for i, line in enumerate(lines):
        if "Loading plugin app:/nativeNX/plugins/world_db_m1.nro" in line:
            start = i
    session = lines[start:]
    hooks = [l for l in session if "[world_db_m2]" in l and ("hooked" in l or "FAIL" in l or "skip" in l)]
    traces = [l for l in session if "[WDB_TRACE]" in l]

    print(f"=== Session starts at line {start + 1} / {len(lines)} ===")
    print(f"Hook log lines: {len(hooks)}, Trace lines: {len(traces)}")
    for h in hooks:
        if any(k in h for k in ("act38", "posLock", "traceChgAct", "airCollision", "FAIL", "skip")):
            print("  HOOK:", h)

    if not traces:
        print("\n[!] No [WDB_TRACE] lines found in latest session.")
        return 0

    print("\n=== FULL [WDB_TRACE] TIMELINE ===")
    for idx, t in enumerate(traces, 1):
        pos = t.find("[WDB_TRACE]")
        print(f"{idx:4d}: {t[pos:]}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
