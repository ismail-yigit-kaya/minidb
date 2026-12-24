# MiniDB Stage 1: SQL and In-Memory Tables

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

> **Note:** The in-memory intermediate version was skipped in the end and the disk-based engine was written directly. This plan is kept as a historical record.

**Goal:** A first MiniDB version that runs SQL from the command line and keeps data in memory.

**Architecture:** SQL text passes through the Lexer and Parser to become a `Statement`, which `Database` executes. Rows are kept ordered by a 64-bit key; in stage 2 a B+ tree replaces this structure.

**Tech Stack:** C++20, CMake, Ninja, MSVC/GCC, doctest

**Spec:** [2026-12-23-minidb-design.md](../specs/2026-12-23-minidb-design.md)

Plans for stages 2-5 are written once the previous stage is done.

## Global Constraints

- C++20. The database uses no external libraries; doctest is used only in tests.
- Types: `INTEGER` (64-bit), `TEXT` (UTF-8), `NULL`. Text is compared in byte order.
- A failed statement leaves no changes.
- The code stays simple enough for someone with little C++ experience: no template tricks or macros, with short comments.
- Identifiers, comments and messages are in English.
- Compiles without warnings using `/W4 /utf-8` on MSVC and `-Wall -Wextra` on GCC.
- The working directory has a long path, so the build directory is kept on a short one (`<build>` below).

## Review Focus

1. `Ayşe` and `İğdır` typed into the Windows console are stored and printed intact (Task 5).
2. `;` and `''` inside text do not split a statement (Tasks 1 and 5).
3. A number beyond the 64-bit range fails instead of silently overflowing. `-9223372036854775808` is valid (Task 2).
4. If a multi-row `INSERT` or `UPDATE` fails midway, the table is unchanged (Tasks 3 and 4).
5. Thousands of nested parentheses produce an error instead of a crash (Task 2).

## Files

| File | Responsibility |
|---|---|
| `src/value.h/.cpp` | Value type, comparison, printing |
| `src/lexer.h/.cpp` | Splitting text into tokens |
| `src/ast.h` | Statement data structures |
| `src/parser.h/.cpp` | Building statements from tokens |
| `src/expression.h/.cpp` | Evaluating `WHERE` conditions |
| `src/database.h/.cpp` | Tables and statement execution |
| `src/splitter.h/.cpp` | Splitting input into statements at `;` |
| `src/console.h/.cpp`, `src/main.cpp` | UTF-8 console and command loop |
| `tests/*_test.cpp` | Unit tests |

---

### Task 1: Project skeleton, values and lexer

**Files:** Create: `CMakeLists.txt`, `.gitignore`, `src/value.*`, `src/lexer.*`, `src/error.h`, `tests/test_main.cpp`, `tests/value_test.cpp`, `tests/lexer_test.cpp`

**Interfaces (Produces):**

```cpp
struct DbError : std::runtime_error { using std::runtime_error::runtime_error; };
using Value = std::variant<std::monostate, int64_t, std::string>; // monostate = NULL
// NULL < INTEGER < TEXT; for ordering only
int compareValues(const Value& a, const Value& b);   // -1, 0, 1
std::string toDisplay(const Value& v);               // NULL -> "NULL"

enum class TokenKind { Identifier, Number, String, Symbol, End };
struct Token { TokenKind kind; std::string text; size_t position; };
std::vector<Token> tokenize(std::string_view sql);   // on error: DbError
```

Keywords arrive as `Identifier`; the Parser handles case. Symbols: `( ) , ; * - = != <> < <= > >=`.

- [ ] **Step 1:** Write the tests:

```cpp
CHECK(compareValues(Value{}, Value{int64_t{0}}) == -1);
CHECK(compareValues(Value{"a"s}, Value{"b"s}) == -1);
CHECK(tokenize("a >= 10")[1].text == ">=");
CHECK(tokenize("'O''Brien; x'")[0].text == "O'Brien; x");
CHECK(tokenize("").at(0).kind == TokenKind::End);
CHECK_THROWS_AS(tokenize("'open"), DbError);
CHECK_THROWS_AS(tokenize("a @ b"), DbError);
```

- [ ] **Step 2:** Define the `minidb_core` library and the `minidb_tests` program in CMake. Get doctest through `FetchContent` with a pinned version.
- [ ] **Step 3:** Run `cmake -S . -B <build> -G Ninja` and `cmake --build <build>`. Expected: undefined function errors.
- [ ] **Step 4:** Write `value.cpp` and `lexer.cpp`.
- [ ] **Step 5:** Build and run `ctest --test-dir <build> --output-on-failure`. Expected: all pass.
- [ ] **Step 6:** Commit: `feat: add values and SQL lexer`

### Task 2: Parser

**Files:** Create: `src/ast.h`, `src/parser.*`, `tests/parser_test.cpp`

**Interfaces:** Consumes: `tokenize`, `Value`, `DbError`. Produces:

```cpp
enum class ColumnType { Integer, Text };
struct ColumnDef { std::string name; ColumnType type; bool primaryKey = false; };

enum class ExprKind { Literal, Column, Compare, And, Or, IsNull, IsNotNull };
enum class CompareOp { Eq, Ne, Lt, Le, Gt, Ge };
struct Expr {
    ExprKind kind;
    Value literal;                       // Literal
    std::string column;                  // Column
    CompareOp op = CompareOp::Eq;        // Compare
    std::unique_ptr<Expr> left, right;   // IsNull uses only left
};

struct CreateTableStmt { std::string table; std::vector<ColumnDef> columns; };
struct DropTableStmt { std::string table; };
struct InsertStmt { std::string table; std::vector<std::vector<Value>> rows; };
struct OrderBy { std::string column; bool descending = false; };
struct SelectStmt {
    std::string table;
    std::vector<std::string> columns;    // empty means *
    bool countStar = false;
    std::unique_ptr<Expr> where;
    std::optional<OrderBy> orderBy;
    std::optional<int64_t> limit;
};
struct Assignment { std::string column; Value value; };
struct UpdateStmt { std::string table; std::vector<Assignment> assignments; std::unique_ptr<Expr> where; };
struct DeleteStmt { std::string table; std::unique_ptr<Expr> where; };
using Statement = std::variant<CreateTableStmt, DropTableStmt, InsertStmt, SelectStmt, UpdateStmt, DeleteStmt>;

Statement parse(std::string_view sql);   // one statement, trailing ';' optional
```

Decisions: `AND` binds before `OR`. `SET` and `VALUES` accept only literals. `PRIMARY KEY` is allowed once and only on an `INTEGER` column. Table and column names are lowercased (ASCII only). Parentheses nest at most 100 deep.

- [ ] **Step 1:** Write the tests:

```cpp
auto s = std::get<SelectStmt>(parse("select name from students where a=1 or b=2 and c=3 order by name desc limit 5;"));
CHECK(s.where->kind == ExprKind::Or);
CHECK(s.where->right->kind == ExprKind::And);
CHECK(s.orderBy->descending);
CHECK(s.limit == 5);
CHECK(std::get<InsertStmt>(parse("INSERT INTO t VALUES (1,'x'),(2,NULL)")).rows.size() == 2);
CHECK(std::get<InsertStmt>(parse("INSERT INTO t VALUES (-9223372036854775808)")).rows[0][0] == Value{INT64_MIN});
CHECK_THROWS_AS(parse("INSERT INTO t VALUES (9223372036854775808)"), DbError);
CHECK_THROWS_AS(parse("SELECT * FROM t WHERE " + std::string(5000, '(') + "a=1"), DbError);
CHECK_THROWS_AS(parse("SELECT * FROM t LIMIT -1"), DbError);
CHECK_THROWS_AS(parse("SELECT FROM t"), DbError);
CHECK_THROWS_AS(parse("DROP TABLE t extra"), DbError);
CHECK_THROWS_AS(parse("CREATE TABLE t (a TEXT PRIMARY KEY)"), DbError);
```

- [ ] **Step 2:** Build and see it fail because `parse` is undefined.
- [ ] **Step 3:** Write `parse` using recursive descent. Error messages give the position and the expected token.
- [ ] **Step 4:** Run the tests. Expected: all pass.
- [ ] **Step 5:** Commit: `feat: add SQL parser`

### Task 3: Tables, INSERT and SELECT

**Files:** Create: `src/expression.*`, `src/database.*`, `tests/database_test.cpp`

**Interfaces:** Consumes: `parse` and the AST types. Produces:

```cpp
using Row = std::vector<Value>;
enum class Truth { False, True, Unknown };
Truth evaluate(const Expr& e, const std::vector<ColumnDef>& columns, const Row& row);
// DbError for unknown columns or mismatched types; called even without rows
void validateExpr(const Expr& e, const std::vector<ColumnDef>& columns);

struct Result { std::vector<std::string> columns; std::vector<Row> rows; int64_t affected = 0; };
class Database { public: Result execute(std::string_view sql); };
```

Decisions: Rows live in a `std::map<int64_t, Row>`, keyed by the primary key or an automatically increasing number. Comparing with `NULL` gives `Unknown` and the row is not selected. A primary key cannot be `NULL`. There is no type conversion. `ORDER BY` is stable and puts `NULL` first.

- [ ] **Step 1:** Write the tests. Each starts with the table `students (id INTEGER PRIMARY KEY, name TEXT, score INTEGER)` and the rows `(1,'Ayşe',90),(2,'Can',75),(3,'Ece',NULL)`:

```cpp
CHECK(db.execute("SELECT name FROM students WHERE score > 80").rows == std::vector<Row>{{"Ayşe"s}});
CHECK(db.execute("SELECT * FROM students WHERE score = NULL").rows.empty());
CHECK(db.execute("SELECT id FROM students WHERE score IS NULL").rows == std::vector<Row>{{int64_t{3}}});
CHECK(db.execute("SELECT COUNT(*) FROM students").rows[0][0] == Value{int64_t{3}});
CHECK(db.execute("SELECT id FROM students ORDER BY score DESC LIMIT 1").rows[0][0] == Value{int64_t{1}});
CHECK_THROWS_AS(db.execute("INSERT INTO students VALUES (4,'Deniz',60),(1,'Again',0)"), DbError);
CHECK(db.execute("SELECT COUNT(*) FROM students").rows[0][0] == Value{int64_t{3}});
CHECK_THROWS_AS(db.execute("INSERT INTO students VALUES ('x','y',1)"), DbError);
CHECK_THROWS_AS(db.execute("SELECT missing FROM students"), DbError);
CHECK_THROWS_AS(db.execute("SELECT * FROM students WHERE score = 'x'"), DbError);
CHECK_THROWS_AS(db.execute("CREATE TABLE students (a TEXT)"), DbError);
```

- [ ] **Step 2:** Build and see it fail.
- [ ] **Step 3:** Write `evaluate`, `validateExpr` and the `CREATE`, `DROP`, `INSERT` and `SELECT` branches. `INSERT` validates all rows before adding any.
- [ ] **Step 4:** Run the tests. Expected: all pass.
- [ ] **Step 5:** Commit: `feat: execute CREATE, DROP, INSERT and SELECT`

### Task 4: UPDATE and DELETE

**Files:** Modify: `src/database.cpp`, `tests/database_test.cpp`

**Interfaces:** Consumes: `Database::execute`. Produces: `UpdateStmt` and `DeleteStmt` support in the same function; `affected` is the number of affected rows.

- [ ] **Step 1:** Write the tests with the same starting data (each group of lines is a separate test):

```cpp
CHECK(db.execute("UPDATE students SET score = 100 WHERE id = 2").affected == 1);
CHECK(db.execute("SELECT score FROM students WHERE id = 2").rows[0][0] == Value{int64_t{100}});

CHECK_THROWS_AS(db.execute("UPDATE students SET id = 9"), DbError);
CHECK(db.execute("SELECT COUNT(*) FROM students WHERE id = 9").rows[0][0] == Value{int64_t{0}});

CHECK(db.execute("UPDATE students SET id = 9 WHERE id = 1").affected == 1);
CHECK(db.execute("SELECT name FROM students WHERE id = 9").rows[0][0] == Value{"Ayşe"s});

CHECK(db.execute("DELETE FROM students WHERE score < 80").affected == 1);
CHECK(db.execute("DELETE FROM students").affected == 2);
```

- [ ] **Step 2:** Build and see it fail.
- [ ] **Step 3:** Write both branches. `UPDATE` first builds the new rows in a separate list and applies them only if no keys collide.
- [ ] **Step 4:** Run the tests. Expected: all pass.
- [ ] **Step 5:** Commit: `feat: execute UPDATE and DELETE`

### Task 5: Command line

**Files:** Create: `src/splitter.*`, `src/console.*`, `src/main.cpp`, `tests/splitter_test.cpp`, `tests/smoke.sql`, `README.md`. Modify: `CMakeLists.txt`

**Interfaces:** Consumes: `Database`, `Result`, `toDisplay`. Produces:

```cpp
class StatementSplitter {
public:
    std::vector<std::string> feed(std::string_view line); // completed statements
    bool pending() const;                                  // is there an unfinished statement
};
std::optional<std::string> readLine();  // UTF-8; empty at end of input
void setupConsole();
```

Decisions: A statement ends with `;`. The prompt is `   ...> ` while a statement is unfinished. `.exit` quits. Errors are printed as `Error: ...` and the loop continues. When the input is not a console, no prompt is printed and any error makes the exit code 1. Windows console input is read with `ReadConsoleW` and converted to UTF-8.

- [ ] **Step 1:** Write the tests:

```cpp
StatementSplitter s;
CHECK(s.feed("SELECT 'a;b'; DROP TABLE t;").size() == 2);
CHECK(s.feed("SELECT *").empty());
CHECK(s.pending());
CHECK(s.feed("FROM t;").size() == 1);
CHECK_FALSE(s.pending());
CHECK(s.feed("INSERT INTO t VALUES ('O''Brien;');").size() == 1);
```

- [ ] **Step 2:** Build and see it fail.
- [ ] **Step 3:** Write the splitter, the console layer and `main`. Output columns are separated by ` | ` and the first line holds the column names.
- [ ] **Step 4:** In `tests/smoke.sql`, create a table, insert `Ayşe` and `İğdır`, and select them. Add it to CTest and check that both names appear in the output.
- [ ] **Step 5:** Run all tests, then open the program in a real console and try typing `Ayşe`.
- [ ] **Step 6:** Document the build steps, an example and the current limitations in the README.
- [ ] **Step 7:** Commit: `feat: add interactive SQL shell`

## End of stage

The code is explained to the user in data-flow order (text, tokens, tree, result), followed by 5 interview questions. Then the plan for stage 2 is written.
