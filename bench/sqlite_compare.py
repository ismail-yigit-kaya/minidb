"""Aynı işleri SQLite ile ölçer (WAL kipi, synchronous=FULL: MiniDB gibi her COMMIT diske zorlanır).

Not: SQLite burada Python üzerinden çağrılır, her çağrıya küçük bir Python maliyeti eklenir.
Komutlar MiniDB'deki gibi her seferinde yeniden ayrıştırılsın diye komut önbelleği kapalıdır.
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
    db.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, n INTEGER, ad TEXT)")
    start = time.perf_counter()
    db.execute("BEGIN")
    for i in range(ROWS):
        db.execute(f"INSERT INTO t VALUES ({i},{i * 7919 % ROWS},'isim {i}')")
    db.execute("COMMIT")
    print(f"toplu_ekleme {ROWS / (time.perf_counter() - start):.0f}")

    def lookup(column):
        rows = db.execute(f"SELECT ad FROM t WHERE {column} = {random.randrange(ROWS)}").fetchall()
        assert len(rows) == 1

    print(f"anahtarla_arama {per_second(50000, lambda: lookup('id')):.0f}")
    print(f"tam_tarama {per_second(20, lambda: lookup('n')):.1f}")
    db.execute("CREATE INDEX i ON t (n)")
    print(f"indeksle_arama {per_second(50000, lambda: lookup('n')):.0f}")
    ids = iter(range(ROWS, 10**9))
    print(f"tekli_commit {per_second(300, lambda: db.execute(f'INSERT INTO t VALUES ({next(ids)},0,{chr(39)}x{chr(39)})')):.0f}")
    db.close()
