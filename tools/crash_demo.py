"""Crash demo: kills the program while it writes, then looks for every acknowledged row.

Usage: python tools/crash_demo.py <minidb program> [--rounds 20]
"""
import argparse
import pathlib
import random
import subprocess
import sys
import tempfile
import threading
import time

sys.stdout.reconfigure(encoding="utf-8")
parser = argparse.ArgumentParser()
parser.add_argument("program")
parser.add_argument("--rounds", type=int, default=20)
args = parser.parse_args()
program = str(pathlib.Path(args.program).resolve())


def query(db, sql):
    p = subprocess.run([program, str(db)], input=sql.encode(), capture_output=True, timeout=60)
    if p.returncode != 0:
        sys.exit("ERROR: " + p.stderr.decode("utf-8"))
    return p.stdout.decode("utf-8").split("\n")


with tempfile.TemporaryDirectory() as folder:
    db = pathlib.Path(folder) / "demo.db"
    query(db, "CREATE TABLE t (id INTEGER PRIMARY KEY, a TEXT); CREATE INDEX i ON t (a);")
    next_id = 0
    for round_no in range(1, args.rounds + 1):
        p = subprocess.Popen([program, str(db)], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        killer = threading.Timer(random.uniform(0.05, 0.5), p.kill)
        killer.start()
        acknowledged = next_id
        try:
            while True:
                p.stdin.write(f"INSERT INTO t VALUES ({acknowledged}, 'row {acknowledged % 97}');\n".encode())
                p.stdin.flush()
                if not p.stdout.readline().endswith(b"\n"):
                    break  # the program died, this row was not acknowledged
                acknowledged += 1
        except OSError:
            pass
        p.wait()
        killer.cancel()
        time.sleep(0.02)
        lines = [line.strip() for line in query(db, ".check\nSELECT COUNT(*) FROM t;")]
        found = int(lines[2])
        # The last row may have been written without its acknowledgement reaching us.
        if lines[0] != "Database is intact" or found not in (acknowledged, acknowledged + 1):
            sys.exit(f"ERROR: {acknowledged} rows acknowledged, {found} rows found")
        print(f"kill {round_no:2}: {acknowledged - next_id:4} new rows acknowledged, all present")
        next_id = found
print(f"No data lost: {args.rounds} kills, {next_id} rows in total")
