#!/usr/bin/env python3
"""Phase 1 Gate: live SIGKILL (kill -9) durability and deterministic replay verification."""

import os
import random
import shutil
import signal
import subprocess
import sys
import tempfile
import time


def main() -> int:
    if len(sys.argv) < 3:
        print("Usage: test_kill9.py <kill9_driver_bin> <replay_bin> [cycles]", file=sys.stderr)
        return 2

    driver_bin = sys.argv[1]
    replay_bin = sys.argv[2]
    cycles = int(sys.argv[3]) if len(sys.argv) > 3 else 15

    tmp_root = tempfile.mkdtemp(prefix="microexchange_kill9_")
    wal_dir = os.path.join(tmp_root, "wal")
    ack_file = os.path.join(tmp_root, "acks.txt")

    try:
        rng = random.Random(2026)
        for cycle in range(1, cycles + 1):
            proc = subprocess.Popen(
                [driver_bin, "run", wal_dir, ack_file, "50000"],
                stdout=subprocess.PIPE,
                stderr=subprocess.PIPE,
                text=True,
            )
            # Wait for recovery/init to finish so SIGKILL hits mid-write
            ready_line = proc.stdout.readline().strip() if proc.stdout else ""
            if ready_line != "READY":
                out_err = proc.stderr.read() if proc.stderr else ""
                print(f"[FAIL cycle {cycle}] driver failed before READY: {out_err}", file=sys.stderr)
                return 1

            delay_s = rng.uniform(0.03, 0.12)
            time.sleep(delay_s)
            if proc.poll() is None:
                os.kill(proc.pid, signal.SIGKILL)
                proc.wait()

            # Verify zero acknowledged orders lost + invariants hold + replay hash matches
            ver = subprocess.run(
                [driver_bin, "verify", wal_dir, ack_file],
                capture_output=True,
                text=True,
                check=False,
            )
            if ver.returncode != 0:
                print(f"[FAIL cycle {cycle}] verify failed:\n{ver.stdout}\n{ver.stderr}", file=sys.stderr)
                return 1

            rep = subprocess.run(
                [replay_bin, wal_dir],
                capture_output=True,
                text=True,
                check=False,
            )
            if rep.returncode != 0:
                print(f"[FAIL cycle {cycle}] replay CLI failed:\n{rep.stderr}", file=sys.stderr)
                return 1

            # Cross-check state_hash between driver verify and standalone replay CLI
            verify_hash = [tok for tok in ver.stdout.split() if tok.startswith("state_hash=")][0]
            replay_hash = [line for line in rep.stdout.splitlines() if line.startswith("state_hash=")][0]
            if verify_hash != replay_hash:
                print(f"[FAIL cycle {cycle}] hash mismatch: {verify_hash} != {replay_hash}", file=sys.stderr)
                return 1

            print(f"[PASS cycle {cycle}/{cycles}] {ver.stdout.strip()}")

        print(f"ALL {cycles} KILL -9 CYCLES PASSED: zero acked orders lost, invariants OK, replay hash exact.")
        return 0
    finally:
        shutil.rmtree(tmp_root, ignore_errors=True)


if __name__ == "__main__":
    raise SystemExit(main())
