# MiniDB: Design

Status: approved and implemented (2026-12-24). "MiniDB" is a working title.

## Purpose

A small SQL database written from scratch in C++, for a computer engineering student's CV. It should demonstrate knowledge of data structures, file systems, memory management and fault tolerance through a working program.

**Way of working (the user's decision):** Claude writes the code. After each stage it explains how the code works and asks likely interview questions.

## Goals

- Run SQL from the command line and keep the data in a single file
- Show by measurement that index lookups are faster than full scans
- Never lose committed data in a crash, and prove it with tests
- Keep the code simple enough for someone with little C++ experience to read and explain

## Out of scope

- Network server, users and permissions
- More than one connection or transaction at a time
- Full SQL compatibility: no subqueries, GROUP BY or ALTER TABLE

**What would count as failure:** the program works, but its owner cannot explain the code in an interview.

## Approaches

| Approach | Advantage | Drawback |
|---|---|---|
| **A. Tables and indexes are both B+ trees (SQLite style)** | One data structure does two jobs, few parts | The tree code must be solid from the start |
| B. Separate heap file + B+ tree index (PostgreSQL style) | Close to textbooks | Needs two storage structures |
| C. LSM tree (RocksDB style) | High write speed | Needs background compaction and overshadows the SQL side |

**Choice: A.** This was Claude's choice. It shows the most concepts with the fewest parts and is easy to explain by comparison with SQLite.

## Example

```
minidb> CREATE TABLE students (id INTEGER PRIMARY KEY, name TEXT, score INTEGER);
minidb> INSERT INTO students VALUES (1, 'Alice', 90), (2, 'Bob', 75);
minidb> SELECT name FROM students WHERE score > 80;
Alice
minidb> EXPLAIN SELECT * FROM students WHERE id = 1;
PRIMARY KEY SEARCH students (id = 1)
```

## Architecture

```
SQL text -> Lexer -> Parser -> Planner -> Executor
                                             |
                                          B+ tree
                                             |
                                     Pager (page cache)
                                        |          |
                                    data file   WAL file
```

Each layer uses only the one below it and is tested on its own.

### SQL coverage

- `CREATE TABLE`, `DROP TABLE`, `CREATE INDEX`
- `INSERT`, `UPDATE`, `DELETE`
- `SELECT`: `WHERE` (comparisons, `AND`, `OR`, `IS NULL`), `ORDER BY`, `LIMIT`, `COUNT(*)`, two-table `INNER JOIN`
- `BEGIN`, `COMMIT`, `ROLLBACK`, `EXPLAIN`
- Types: `INTEGER` (64-bit), `TEXT` (UTF-8), `NULL`. Text is compared in byte order.

Without `BEGIN`, every statement is its own transaction. A failed statement leaves no changes. An error inside an open transaction rolls back the whole transaction.

### B+ tree

- A table tree is keyed by a 64-bit integer: the `INTEGER PRIMARY KEY` if there is one, otherwise an automatic row number.
- A secondary index is keyed by `(value, row key)`, which supports repeated values.
- Leaves are linked, and range scans follow the links.
- An encoded row or index key is at most 900 bytes; anything larger is rejected with a clear error. There are no overflow pages.
- Deleting returns only completely empty pages to the free list. Underfull pages are not merged; the README lists this as a limitation.

### Pager

- Pages are 4096 bytes. The first page holds the format version, the free list and the catalog root.
- The cache uses LRU eviction.
- Uncommitted changes are never written to disk. When a page first changes in a transaction, its old content is kept in memory and `ROLLBACK` restores it.
- The cost: the pages a transaction changes must fit in the cache. If they do not, the transaction fails and is rolled back.
- A file lock prevents a second process from opening the same database.

### WAL and recovery

1. `COMMIT` appends the full changed pages to the WAL with checksums, adds a commit record and syncs to disk (`FlushFileBuffers` on Windows, `fsync` on Linux). Only then does the statement succeed.
2. Committed pages may be written to the data file later; the WAL copy stays in place meanwhile.
3. With no transaction open, a checkpoint writes all committed pages to the data file, syncs it and only then resets the WAL.
4. On open, the WAL is read from the start. Transactions with an intact commit record are applied, and reading stops at the first damaged or partial record.

### Planner

Rule-based: a primary key condition uses a tree search, a condition on an indexed column uses the index, and anything else is a full scan. Conditions containing `OR` use a full scan. `JOIN` is a nested loop that uses a suitable key on the right table if there is one.

## Tests and evidence

- Unit tests for every layer
- Random operations on the B+ tree, compared with `std::map`
- Cutting the WAL at any byte position and reopening: the result must always be a committed state
- A fake file layer that simulates write and sync errors
- A demo that kills the process while it writes. This alone does not prove safety against power loss, which is why the two tests above are also needed.
- Benchmarks: index lookup against full scan, and SQLite with the same durability setting. Only measured numbers go on the CV.

## Tools

C++20, CMake, MSVC and GCC. doctest for tests. GitHub Actions builds on Windows and Linux. The database itself uses no external libraries.

## Stages

Each stage ends with a working program, passing tests and a short explanation.

1. SQL parser and in-memory tables
2. Pager and B+ tree, moving data to disk
3. Transactions, WAL and crash recovery
4. Secondary indexes, planner, `EXPLAIN`, `JOIN`
5. Benchmarks, README, CI and crash demo

The project is ready for a CV by the end of stage 3.

## Left to the implementer

Class and file names, the byte layout inside pages, the default cache size, error messages and checkpoint frequency.
