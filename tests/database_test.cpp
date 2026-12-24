#include <doctest/doctest.h>

#include <random>

#include "database.h"
#include "error.h"
using namespace std::string_literals;

static std::unique_ptr<Database> sample() {
    auto db = Database::inMemory();
    db->execute("CREATE TABLE ogrenci (id INTEGER PRIMARY KEY, ad TEXT, puan INTEGER)");
    db->execute("INSERT INTO ogrenci VALUES (1,'Ayşe',90),(2,'Can',75),(3,'Ece',NULL)");
    return db;
}
static int64_t number(Database& db, const std::string& sql) {
    return std::get<int64_t>(db.execute(sql).rows.at(0).at(0));
}
static std::string plan(Database& db, const std::string& sql, size_t line = 0) {
    return std::get<std::string>(db.execute("EXPLAIN " + sql).rows.at(line).at(0));
}

TEST_CASE("select, null ve sıralama") {
    auto db = sample();
    CHECK(db->execute("SELECT ad FROM ogrenci WHERE puan > 80").rows == std::vector<Row>{{"Ayşe"s}});
    CHECK(db->execute("SELECT * FROM ogrenci WHERE puan = NULL").rows.empty());
    CHECK(number(*db, "SELECT id FROM ogrenci WHERE puan IS NULL") == 3);
    CHECK(number(*db, "SELECT COUNT(*) FROM ogrenci WHERE puan IS NOT NULL OR id = 3") == 3);
    CHECK(number(*db, "SELECT id FROM ogrenci ORDER BY puan DESC LIMIT 1") == 1);
    CHECK(number(*db, "SELECT id FROM ogrenci ORDER BY puan") == 3);
    CHECK(db->execute("SELECT * FROM ogrenci LIMIT 0").rows.empty());
    CHECK(db->execute("SELECT * FROM ogrenci LIMIT 2").rows.size() == 2);
    CHECK(db->execute("SELECT ad, id FROM ogrenci").columns == std::vector<std::string>{"ad", "id"});
}

TEST_CASE("hatalı komut hiçbir değişiklik bırakmaz") {
    auto db = sample();
    for (const char* sql :
         {"INSERT INTO ogrenci VALUES (4,'Deniz',60),(1,'Tekrar',0)", "INSERT INTO ogrenci VALUES ('x','y',1)",
          "INSERT INTO ogrenci VALUES (NULL,'y',1)", "INSERT INTO ogrenci VALUES (9,'y')",
          "SELECT yok FROM ogrenci", "SELECT * FROM yok", "SELECT * FROM ogrenci WHERE puan = 'x'",
          "CREATE TABLE ogrenci (a TEXT)", "UPDATE ogrenci SET id = 9", "UPDATE ogrenci SET puan='x'",
          "UPDATE ogrenci SET puan=1, puan=2", "COMMIT", "ROLLBACK"})
        CHECK_THROWS_AS(db->execute(sql), DbError);
    CHECK_THROWS_AS(db->execute("INSERT INTO ogrenci VALUES (5,'" + std::string(1000, 'a') + "',1)"), DbError);
    CHECK(number(*db, "SELECT COUNT(*) FROM ogrenci") == 3);
    CHECK(number(*db, "SELECT COUNT(*) FROM ogrenci WHERE id = 9") == 0);
    db->verify();
}

TEST_CASE("update ve delete") {
    auto db = sample();
    CHECK(db->execute("UPDATE ogrenci SET puan = 100 WHERE id = 2").affected == 1);
    CHECK(number(*db, "SELECT puan FROM ogrenci WHERE id = 2") == 100);
    CHECK(db->execute("UPDATE ogrenci SET id = 9 WHERE id = 1").affected == 1);
    CHECK(db->execute("SELECT ad FROM ogrenci WHERE id = 9").rows == std::vector<Row>{{"Ayşe"s}});
    CHECK(db->execute("DELETE FROM ogrenci WHERE puan < 95").affected == 1);
    CHECK(db->execute("DELETE FROM ogrenci").affected == 2);
    db->verify();
}

TEST_CASE("işlemler: commit, rollback ve hata") {
    auto db = sample();
    db->execute("BEGIN");
    db->execute("DELETE FROM ogrenci");
    db->execute("CREATE TABLE gecici (a TEXT)");
    db->execute("ROLLBACK");
    CHECK(number(*db, "SELECT COUNT(*) FROM ogrenci") == 3);
    CHECK_THROWS_AS(db->execute("SELECT * FROM gecici"), DbError);

    db->execute("BEGIN");
    db->execute("DELETE FROM ogrenci WHERE id = 1");
    db->execute("COMMIT");
    CHECK(number(*db, "SELECT COUNT(*) FROM ogrenci") == 2);

    db->execute("BEGIN");
    db->execute("DELETE FROM ogrenci");
    CHECK_THROWS_AS(db->execute("SELEC"), DbError);
    CHECK_FALSE(db->inTransaction());
    CHECK(number(*db, "SELECT COUNT(*) FROM ogrenci") == 2);
    db->verify();
}

TEST_CASE("birincil anahtarsız tablo ve drop table") {
    auto db = Database::inMemory();
    db->execute("CREATE TABLE notlar (metin TEXT)");
    db->execute("CREATE INDEX i ON notlar (metin)");
    for (int i = 0; i < 300; i++) db->execute("INSERT INTO notlar VALUES ('aynı')");
    CHECK(number(*db, "SELECT COUNT(*) FROM notlar WHERE metin = 'aynı'") == 300);
    CHECK_THROWS_AS(db->execute("CREATE TABLE i (a TEXT)"), DbError);
    db->execute("DROP TABLE notlar");
    db->verify();
    db->execute("CREATE TABLE i (a TEXT)");
}

TEST_CASE("planlayıcı doğru yolu seçer") {
    auto db = sample();
    db->execute("CREATE INDEX puan_i ON ogrenci (puan)");
    CHECK(plan(*db, "SELECT * FROM ogrenci WHERE id = 1") == "PRIMARY KEY SEARCH ogrenci (id = 1)");
    CHECK(plan(*db, "SELECT * FROM ogrenci WHERE 1 < id AND id <= 3") ==
          "PRIMARY KEY RANGE ogrenci (id > 1 AND id <= 3)");
    CHECK(plan(*db, "SELECT * FROM ogrenci WHERE puan = 75 AND id > 0") ==
          "INDEX SEARCH puan_i ON ogrenci (puan = 75)");
    CHECK(plan(*db, "SELECT * FROM ogrenci WHERE id = 1 OR puan = 75") == "FULL SCAN ogrenci");
    CHECK(plan(*db, "SELECT * FROM ogrenci WHERE ad = 'Can'") == "FULL SCAN ogrenci");
    CHECK(plan(*db, "SELECT * FROM ogrenci ORDER BY ad", 1) == "SORT ad");
}

TEST_CASE("join") {
    auto db = sample();
    db->execute("CREATE TABLE ders (ogrenci_id INTEGER, ad TEXT)");
    db->execute("INSERT INTO ders VALUES (1,'Fizik'),(1,'Kimya'),(2,'Fizik'),(7,'Boş'),(NULL,'Yok')");
    const std::string sql =
        "SELECT ogrenci.ad, ders.ad FROM ders JOIN ogrenci ON ders.ogrenci_id = ogrenci.id ";
    CHECK(plan(*db, sql, 1) == "NESTED LOOP PRIMARY KEY SEARCH ogrenci (id = ders.ogrenci_id)");
    CHECK(db->execute(sql + "WHERE ders.ad = 'Fizik'").rows ==
          std::vector<Row>{{"Ayşe"s, "Fizik"s}, {"Can"s, "Fizik"s}});
    CHECK(db->execute(sql + "LIMIT 2").rows.size() == 2);
    CHECK_THROWS_AS(db->execute("SELECT ad FROM ders JOIN ogrenci ON ogrenci_id = id"), DbError);
    CHECK_THROWS_AS(db->execute("SELECT * FROM ders JOIN ders ON ad = ad"), DbError);
}

TEST_CASE("indeksli tablo, indekssiz tabloyla aynı sonucu verir") {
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
