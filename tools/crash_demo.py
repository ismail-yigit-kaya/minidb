"""Çökme demosu: veri yazılırken programı zorla kapatır, sonra onaylanan her satırı arar.

Kullanım: python tools/crash_demo.py <minidb programı> [--rounds 20]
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
        sys.exit("HATA: " + p.stderr.decode("utf-8"))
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
                p.stdin.write(f"INSERT INTO t VALUES ({acknowledged}, 'satır {acknowledged % 97}');\n".encode())
                p.stdin.flush()
                if not p.stdout.readline().endswith(b"\n"):
                    break  # program öldü, bu satır onaylanmadı
                acknowledged += 1
        except OSError:
            pass
        p.wait()
        killer.cancel()
        time.sleep(0.02)
        lines = [line.strip() for line in query(db, ".check\nSELECT COUNT(*) FROM t;")]
        found = int(lines[2])
        # Son satır yazılmış ama onayı bize ulaşmamış olabilir.
        if lines[0] != "Veritabanı sağlam" or found not in (acknowledged, acknowledged + 1):
            sys.exit(f"HATA: {acknowledged} satır onaylandı, {found} satır bulundu")
        print(f"{round_no:2}. zorla kapatma: {acknowledged - next_id:4} yeni satır onaylandı, hepsi yerinde")
        next_id = found
print(f"Kayıp yok: {args.rounds} kapatma, toplam {next_id} satır")
