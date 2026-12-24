"""Runs the same benchmarks on SQLite (WAL mode, synchronous=FULL: like MiniDB, every COMMIT is synced).

Note: SQLite is called through Python here, which adds a small cost to every call.
The statement cache is off so that, as in MiniDB, every statement is parsed again.
"""
import pathlib
import random
import sqlite3
import statistics
import sys
import tempfile
import time

ROWS = 100000


def per_second(operations, work):
    rates = []
    for _ in range(3):
        start = time.perf_counter()
        for _ in range(operations):
            work()
        rates.append(operations / (time.perf_counter() - start))
    return statistics.median(rates)


with tempfile.TemporaryDirectory(dir=sys.argv[1] if len(sys.argv) > 1 else None) as folder:
    db = sqlite3.connect(pathlib.Path(folder) / "s.db", isolation_level=None, cached_statements=0)
    db.execute("PRAGMA journal_mode=WAL")
    db.execute("PRAGMA synchronous=FULL")
    db.execute("PRAGMA cache_size=-32768")
    db.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, n INTEGER, name TEXT)")
    start = time.perf_counter()
    db.execute("BEGIN")
    for i in range(ROWS):
        db.execute(f"INSERT INTO t VALUES ({i},{i * 7919 % ROWS},'name {i}')")
    db.execute("COMMIT")
    print(f"bulk_insert {ROWS / (time.perf_counter() - start):.0f}")

    def lookup(column):
        rows = db.execute(f"SELECT name FROM t WHERE {column} = {random.randrange(ROWS)}").fetchall()
        assert len(rows) == 1

    print(f"primary_key_lookup {per_second(50000, lambda: lookup('id')):.0f}")
    print(f"full_scan {per_second(20, lambda: lookup('n')):.1f}")
    db.execute("CREATE INDEX i ON t (n)")
    print(f"index_lookup {per_second(50000, lambda: lookup('n')):.0f}")
    ids = iter(range(ROWS, 10**9))
    print(f"single_commit {per_second(300, lambda: db.execute(f'INSERT INTO t VALUES ({next(ids)},0,{chr(39)}x{chr(39)})')):.0f}")
    db.close()
