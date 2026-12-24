# MiniDB

A small SQL database written from scratch in C++20. It uses no external libraries: the SQL parser, B+ tree, page cache and crash recovery all live in this repository.

```
minidb> CREATE TABLE students (id INTEGER PRIMARY KEY, name TEXT, score INTEGER);
OK
minidb> INSERT INTO students VALUES (1, 'Alice', 90), (2, 'Bob', 75);
2 row(s) affected
minidb> SELECT name FROM students WHERE score > 80;
name
Alice
minidb> EXPLAIN SELECT * FROM students WHERE id = 1;
plan
PRIMARY KEY SEARCH students (id = 1)
```

## Features

- `CREATE TABLE`, `CREATE INDEX`, `DROP TABLE`, `INSERT`, `UPDATE`, `DELETE`
- `SELECT` with `WHERE`, `AND`/`OR`, `IS NULL`, `ORDER BY`, `LIMIT`, `COUNT(*)` and two-table `INNER JOIN`
- `BEGIN`, `COMMIT`, `ROLLBACK`; a failed statement leaves no changes behind
- Crash recovery with a write-ahead log
- A planner that uses the primary key and indexes, and `EXPLAIN`

## Architecture

```
SQL text -> Lexer -> Parser -> Planner -> Executor (database.cpp)
                                              |
                                          B+ tree (btree.cpp)
                                              |
                                        Page cache (pager.cpp)
                                          |            |
                                      data file     WAL (wal.cpp)
```

## Building

Requires CMake 3.20+ and a compiler with C++20 support.

```
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

On Windows, `nmake` can fail when the directory path contains non-ASCII letters. In that case, open the "x64 Native Tools" command prompt and add `-G Ninja -DCMAKE_BUILD_TYPE=Release` to the first command.

Run it with `minidb school.db`. Without a file name, data is kept in memory only. `.check` verifies the database and `.exit` quits.

## How durability is tested

- A fake disk records every write and `fsync`. The tests simulate a power loss **after every single operation**: unsynced writes are lost, cut short or missing a sector in the middle. The database must return to a committed state every time.
- Bytes in the WAL are damaged one at a time; a damaged transaction must not be applied.
- `tools/crash_demo.py` kills the real program while it writes, then looks for every acknowledged row:

```
python tools/crash_demo.py <minidb program>
```

## Benchmarks

Operations per second on a table with 100,000 rows. Median of three runs; Intel i7-12650H, Ubuntu (WSL2), GCC 15 `-O2`.

| Operation | MiniDB | SQLite 3.46 (from Python) |
|---|---|---|
| Primary key lookup | 716,000 | 289,000 |
| Index lookup | 556,000 | 225,000 |
| Full scan | 164 | 534 |
| Bulk insert in one transaction | 419,000 | 517,000 |
| One `COMMIT` per row | 442 | 815 |

- In MiniDB, an index lookup is about **3,400 times** faster than running the same query as a full scan.
- The lookup rows do not show that MiniDB is faster than SQLite: SQLite is called through Python, which adds a cost to every query. Even with that cost, SQLite is about 3 times faster at full scans and about 2 times faster at single-row commits.
- Both sync every `COMMIT` to disk (SQLite: WAL mode, `synchronous=FULL`).

To run them again: `minidb_bench <directory>` and `python bench/sqlite_compare.py <directory>`.

## Limitations

- One process and one transaction at a time; there is no network server.
- A row, including its key, can be at most 900 bytes.
- The pages changed by a transaction must fit in the 32 MB cache. This also applies to `CREATE INDEX`, `DROP TABLE` and an unconditional `DELETE` on very large tables.
- Deleting reclaims only pages that become completely empty; underfull pages are not merged.
- There is no `GROUP BY`, subquery or `ALTER TABLE` support.

## License

[MIT](LICENSE). The bundled test framework, [doctest](https://github.com/doctest/doctest), is also under the MIT license.
