#include <doctest/doctest.h>

#include <random>

#include "database.h"
#include "error.h"
using namespace std::string_literals;

static std::unique_ptr<Database> sample() {
    auto db = Database::inMemory();
    db->execute("CREATE TABLE students (id INTEGER PRIMARY KEY, name TEXT, score INTEGER)");
    db->execute("INSERT INTO students VALUES (1,'Ayşe',90),(2,'Can',75),(3,'Ece',NULL)");
    return db;
}
static int64_t number(Database& db, const std::string& sql) {
    return std::get<int64_t>(db.execute(sql).rows.at(0).at(0));
}
static std::string plan(Database& db, const std::string& sql, size_t line = 0) {
    return std::get<std::string>(db.execute("EXPLAIN " + sql).rows.at(line).at(0));
}

TEST_CASE("select, null and ordering") {
    auto db = sample();
    CHECK(db->execute("SELECT name FROM students WHERE score > 80").rows == std::vector<Row>{{"Ayşe"s}});
    CHECK(db->execute("SELECT * FROM students WHERE score = NULL").rows.empty());
    CHECK(number(*db, "SELECT id FROM students WHERE score IS NULL") == 3);
    CHECK(number(*db, "SELECT COUNT(*) FROM students WHERE score IS NOT NULL OR id = 3") == 3);
    CHECK(number(*db, "SELECT id FROM students ORDER BY score DESC LIMIT 1") == 1);
    CHECK(number(*db, "SELECT id FROM students ORDER BY score") == 3);
    CHECK(db->execute("SELECT * FROM students LIMIT 0").rows.empty());
    CHECK(db->execute("SELECT * FROM students LIMIT 2").rows.size() == 2);
    CHECK(db->execute("SELECT name, id FROM students").columns == std::vector<std::string>{"name", "id"});
}

TEST_CASE("a failed statement leaves no changes") {
    auto db = sample();
    for (const char* sql :
         {"INSERT INTO students VALUES (4,'Deniz',60),(1,'Tekrar',0)", "INSERT INTO students VALUES ('x','y',1)",
          "INSERT INTO students VALUES (NULL,'y',1)", "INSERT INTO students VALUES (9,'y')",
          "SELECT missing FROM students", "SELECT * FROM missing", "SELECT * FROM students WHERE score = 'x'",
          "CREATE TABLE students (a TEXT)", "UPDATE students SET id = 9", "UPDATE students SET score='x'",
          "UPDATE students SET score=1, score=2", "COMMIT", "ROLLBACK"})
        CHECK_THROWS_AS(db->execute(sql), DbError);
    CHECK_THROWS_AS(db->execute("INSERT INTO students VALUES (5,'" + std::string(1000, 'a') + "',1)"), DbError);
    CHECK(number(*db, "SELECT COUNT(*) FROM students") == 3);
    CHECK(number(*db, "SELECT COUNT(*) FROM students WHERE id = 9") == 0);
    db->verify();
}

TEST_CASE("update and delete") {
    auto db = sample();
    CHECK(db->execute("UPDATE students SET score = 100 WHERE id = 2").affected == 1);
    CHECK(number(*db, "SELECT score FROM students WHERE id = 2") == 100);
    CHECK(db->execute("UPDATE students SET id = 9 WHERE id = 1").affected == 1);
    CHECK(db->execute("SELECT name FROM students WHERE id = 9").rows == std::vector<Row>{{"Ayşe"s}});
    CHECK(db->execute("DELETE FROM students WHERE score < 95").affected == 1);
    CHECK(db->execute("DELETE FROM students").affected == 2);
    db->verify();
}

TEST_CASE("transactions: commit, rollback and errors") {
    auto db = sample();
    db->execute("BEGIN");
    db->execute("DELETE FROM students");
    db->execute("CREATE TABLE temporary (a TEXT)");
    db->execute("ROLLBACK");
    CHECK(number(*db, "SELECT COUNT(*) FROM students") == 3);
    CHECK_THROWS_AS(db->execute("SELECT * FROM temporary"), DbError);

    db->execute("BEGIN");
    db->execute("DELETE FROM students WHERE id = 1");
    db->execute("COMMIT");
    CHECK(number(*db, "SELECT COUNT(*) FROM students") == 2);

    db->execute("BEGIN");
    db->execute("DELETE FROM students");
    CHECK_THROWS_AS(db->execute("SELEC"), DbError);
    CHECK_FALSE(db->inTransaction());
    CHECK(number(*db, "SELECT COUNT(*) FROM students") == 2);
    db->verify();
}

TEST_CASE("table without a primary key, and drop table") {
    auto db = Database::inMemory();
    db->execute("CREATE TABLE notes (body TEXT)");
    db->execute("CREATE INDEX i ON notes (body)");
    for (int i = 0; i < 300; i++) db->execute("INSERT INTO notes VALUES ('same')");
    CHECK(number(*db, "SELECT COUNT(*) FROM notes WHERE body = 'same'") == 300);
    CHECK_THROWS_AS(db->execute("CREATE TABLE i (a TEXT)"), DbError);
    db->execute("DROP TABLE notes");
    db->verify();
    db->execute("CREATE TABLE i (a TEXT)");
}

TEST_CASE("the planner picks the right path") {
    auto db = sample();
    db->execute("CREATE INDEX score_i ON students (score)");
    CHECK(plan(*db, "SELECT * FROM students WHERE id = 1") == "PRIMARY KEY SEARCH students (id = 1)");
    CHECK(plan(*db, "SELECT * FROM students WHERE 1 < id AND id <= 3") ==
          "PRIMARY KEY RANGE students (id > 1 AND id <= 3)");
    CHECK(plan(*db, "SELECT * FROM students WHERE score = 75 AND id > 0") ==
          "INDEX SEARCH score_i ON students (score = 75)");
    CHECK(plan(*db, "SELECT * FROM students WHERE id = 1 OR score = 75") == "FULL SCAN students");
    CHECK(plan(*db, "SELECT * FROM students WHERE name = 'Can'") == "FULL SCAN students");
    CHECK(plan(*db, "SELECT * FROM students ORDER BY name", 1) == "SORT name");
}

TEST_CASE("join") {
    auto db = sample();
    db->execute("CREATE TABLE courses (student_id INTEGER, name TEXT)");
    db->execute("INSERT INTO courses VALUES (1,'Physics'),(1,'Chemistry'),(2,'Physics'),(7,'Unused'),(NULL,'None')");
    const std::string sql =
        "SELECT students.name, courses.name FROM courses JOIN students ON courses.student_id = students.id ";
    CHECK(plan(*db, sql, 1) == "NESTED LOOP PRIMARY KEY SEARCH students (id = courses.student_id)");
    CHECK(db->execute(sql + "WHERE courses.name = 'Physics'").rows ==
          std::vector<Row>{{"Ayşe"s, "Physics"s}, {"Can"s, "Physics"s}});
    CHECK(db->execute(sql + "LIMIT 2").rows.size() == 2);
    CHECK_THROWS_AS(db->execute("SELECT name FROM courses JOIN students ON student_id = id"), DbError);
    CHECK_THROWS_AS(db->execute("SELECT * FROM courses JOIN courses ON name = name"), DbError);
}

TEST_CASE("indexed and unindexed tables give the same results") {
    auto db = Database::inMemory();
    db->execute("CREATE TABLE a (id INTEGER PRIMARY KEY, n INTEGER, t TEXT)");
    db->execute("CREATE TABLE b (id INTEGER, n INTEGER, t TEXT)");
    db->execute("CREATE INDEX an ON a (n)");
    db->execute("CREATE INDEX at ON a (t)");
    std::mt19937 random(7);
    const auto text = [&] { return "'" + std::string(random() % 3, 'a') + std::to_string(random() % 9) + "'"; };
    const auto num = [&] { return std::to_string(static_cast<int>(random() % 21) - 10); };
    const std::vector<std::string> ops = {"=", "<", "<=", ">", ">=", "!="};
    const auto condition = [&] {
        const std::string op = " " + ops[random() % ops.size()] + " ";
        switch (random() % 5) {
            case 0: return "id" + op + std::to_string(random() % 400);
            case 1: return "t" + op + text();
            case 2: return num() + op + "n";
            case 3: return "n IS NULL"s;
            default: return "n" + op + num();
        }
    };
    int next = 0;
    for (int step = 0; step < 1200; step++) {
        const auto both = [&](const std::string& before, const std::string& after) {
            const auto x = db->execute(before + "a" + after), y = db->execute(before + "b" + after);
            CHECK(x.rows == y.rows);
            CHECK(x.affected == y.affected);
        };
        const std::string where = " WHERE " + condition() + (random() % 3 ? " AND " : " OR ") + condition();
        const unsigned kind = random() % 10;
        if (kind < 5)
            both("INSERT INTO ", " VALUES (" + std::to_string(next++) + "," +
                                     (random() % 6 ? num() : "NULL") + "," + text() + ")");
        else if (kind == 5) both("UPDATE ", " SET n = " + num() + ", t = " + text() + where);
        else if (kind == 6 && random() % 3 == 0) both("DELETE FROM ", where);
        both("SELECT id, n, t FROM ", where + " ORDER BY id");
    }
    db->verify();
}
