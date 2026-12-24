#include <doctest/doctest.h>

#include "error.h"
#include "lexer.h"
#include "parser.h"
#include "splitter.h"
using namespace std::string_literals;

TEST_CASE("değerler sıralanır") {
    CHECK(compareValues(Value{}, Value{int64_t{0}}) == -1);
    CHECK(compareValues(Value{"a"s}, Value{"b"s}) == -1);
    CHECK(compareValues(Value{"z"s}, Value{"ç"s}) == -1);  // bayt sırası
    CHECK(toDisplay(Value{}) == "NULL");
}

TEST_CASE("lexer") {
    CHECK(tokenize("a >= 10")[1].text == ">=");
    CHECK(tokenize("'O''Brien; x'")[0].text == "O'Brien; x");
    CHECK(tokenize("").at(0).kind == TokenKind::End);
    CHECK_THROWS_AS(tokenize("'yarim"), DbError);
    CHECK_THROWS_AS(tokenize("a @ b"), DbError);
    CHECK_THROWS_AS(tokenize("12ab"), DbError);
}

TEST_CASE("parser: select") {
    auto s = std::get<SelectStmt>(
        parse("select ad from ogrenci where a=1 or b=2 and c=3 order by ad desc limit 5;"));
    CHECK(s.where->kind == ExprKind::Or);
    CHECK(s.where->right->kind == ExprKind::And);
    CHECK(s.orderBy->descending);
    CHECK(s.limit == 5);
    auto j = std::get<SelectStmt>(parse("SELECT a.x FROM a INNER JOIN b ON a.x = b.y"));
    CHECK(j.join->table == "b");
    CHECK(j.columns[0].table == "a");
    CHECK(std::get<SelectStmt>(parse("SELECT COUNT(*) FROM t")).countStar);
}

TEST_CASE("parser: sayı sınırları") {
    CHECK(std::get<InsertStmt>(parse("INSERT INTO t VALUES (1,'x'),(2,NULL)")).rows.size() == 2);
    CHECK(std::get<InsertStmt>(parse("INSERT INTO t VALUES (-9223372036854775808)")).rows[0][0] ==
          Value{INT64_MIN});
    CHECK_THROWS_AS(parse("INSERT INTO t VALUES (9223372036854775808)"), DbError);
}

TEST_CASE("parser: hatalı ve aşırı girişler hata verir, çökmez") {
    for (const char* sql :
         {"", ";", "SELECT FROM t", "SELECT * FROM t LIMIT -1", "DROP TABLE t fazla", "SELECT", "COUNT",
          "CREATE TABLE t (a TEXT PRIMARY KEY)", "CREATE TABLE t (a TEXT, a TEXT)", "CREATE TABLE t ()",
          "SELECT * FROM t WHERE a", "SELECT * FROM a INNER b", "INSERT INTO t VALUES ()"})
        CHECK_THROWS_AS(parse(sql), DbError);
    CHECK_THROWS_AS(parse("SELECT * FROM t WHERE " + std::string(5000, '(') + "a=1"), DbError);
    std::string chain = "SELECT * FROM t WHERE a=1";
    for (int i = 0; i < 100000; i++) chain += " AND a=1";
    CHECK_THROWS_AS(parse(chain), DbError);
}

TEST_CASE("komut bölücü") {
    StatementSplitter s;
    CHECK(s.feed("SELECT 'a;b'; DROP TABLE t;").size() == 2);
    CHECK(s.feed("SELECT *").empty());
    CHECK(s.pending());
    CHECK(s.feed("FROM t;").size() == 1);
    CHECK_FALSE(s.pending());
    CHECK(s.feed("INSERT INTO t VALUES ('O''Brien;');").size() == 1);
    CHECK(s.feed("  ;; ").empty());
    CHECK_FALSE(s.pending());
}
