# MiniDB Aşama 1: SQL ve Bellekte Tablolar

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Komut satırından SQL çalıştıran, veriyi bellekte tutan ilk MiniDB sürümü.

**Architecture:** SQL metni Lexer ve Parser'dan geçip bir `Statement` olur, `Database` onu çalıştırır. Satırlar 64 bit anahtarla sıralı tutulur, 2. aşamada bu yapının yerini B+ ağacı alır.

**Tech Stack:** C++20, CMake, Ninja, MSVC/GCC, doctest

**Spec:** [2026-12-23-minidb-design.md](../specs/2026-12-23-minidb-design.md)

2-5. aşamaların planı, önceki aşama bitince yazılır.

## Global Constraints

- C++20. Veritabanı dış kütüphane kullanmaz, doctest yalnızca testlerdedir.
- Türler: `INTEGER` (64 bit), `TEXT` (UTF-8), `NULL`. Metinler bayt sırasına göre karşılaştırılır.
- Hata veren komut hiçbir değişiklik bırakmaz.
- Kod, C++'ı az bilen birinin okuyabileceği sadelikte olur: şablon hilesi ve makro yok, kısa Türkçe yorumlar var.
- Kod adları İngilizce, kullanıcıya görünen mesajlar Türkçedir.
- MSVC'de `/W4 /utf-8`, GCC'de `-Wall -Wextra` ile uyarısız derlenir.
- Çalışma klasörünün yolu uzun olduğundan derleme klasörü kısa bir yolda tutulur (aşağıda `<build>`).

## Review Focus

1. Windows konsolunda yazılan `Ayşe`, `İğdır` bozulmadan saklanır ve yazdırılır (Görev 5).
2. Metin içindeki `;` ve `''` komutu bölmez (Görev 1 ve 5).
3. 64 bit sınırını aşan sayı sessizce taşmaz, hata verir. `-9223372036854775808` geçerlidir (Görev 2).
4. Çok satırlı `INSERT` veya `UPDATE` ortada hata verirse tablo aynı kalır (Görev 3 ve 4).
5. Binlerce iç içe parantez programı çökertmez, hata verir (Görev 2).

## Dosyalar

| Dosya | Sorumluluk |
|---|---|
| `src/value.h/.cpp` | Değer türü, karşılaştırma, yazdırma |
| `src/lexer.h/.cpp` | Metni parçalara ayırma |
| `src/ast.h` | Komutların veri yapıları |
| `src/parser.h/.cpp` | Parçalardan komut üretme |
| `src/expression.h/.cpp` | `WHERE` koşulunu hesaplama |
| `src/database.h/.cpp` | Tablolar ve komutları çalıştırma |
| `src/splitter.h/.cpp` | Girişi `;` ile komutlara bölme |
| `src/console.h/.cpp`, `src/main.cpp` | UTF-8 konsol ve komut döngüsü |
| `tests/*_test.cpp` | Birim testleri |

---

### Görev 1: Proje iskeleti, değerler ve lexer

**Files:** Create: `CMakeLists.txt`, `.gitignore`, `src/value.*`, `src/lexer.*`, `src/error.h`, `tests/test_main.cpp`, `tests/value_test.cpp`, `tests/lexer_test.cpp`

**Interfaces (Produces):**

```cpp
struct DbError : std::runtime_error { using std::runtime_error::runtime_error; };
using Value = std::variant<std::monostate, int64_t, std::string>; // monostate = NULL
// NULL < INTEGER < TEXT; yalnızca sıralama içindir
int compareValues(const Value& a, const Value& b);   // -1, 0, 1
std::string toDisplay(const Value& v);               // NULL -> "NULL"

enum class TokenKind { Identifier, Number, String, Symbol, End };
struct Token { TokenKind kind; std::string text; size_t position; };
std::vector<Token> tokenize(std::string_view sql);   // hata: DbError
```

Anahtar kelimeler `Identifier` olarak gelir, büyük/küçük harf ayrımını Parser yapar. Semboller: `( ) , ; * - = != <> < <= > >=`.

- [ ] **Adım 1:** Testleri yaz:

```cpp
CHECK(compareValues(Value{}, Value{int64_t{0}}) == -1);
CHECK(compareValues(Value{"a"s}, Value{"b"s}) == -1);
CHECK(tokenize("a >= 10")[1].text == ">=");
CHECK(tokenize("'O''Brien; x'")[0].text == "O'Brien; x");
CHECK(tokenize("").at(0).kind == TokenKind::End);
CHECK_THROWS_AS(tokenize("'yarim"), DbError);
CHECK_THROWS_AS(tokenize("a @ b"), DbError);
```

- [ ] **Adım 2:** CMake'te `minidb_core` kütüphanesini ve `minidb_tests` programını tanımla. doctest'i sürümü sabitlenmiş `FetchContent` ile al.
- [ ] **Adım 3:** `cmake -S . -B <build> -G Ninja` ve `cmake --build <build>` çalıştır. Beklenen: tanımsız fonksiyon hatası.
- [ ] **Adım 4:** `value.cpp` ve `lexer.cpp` dosyalarını yaz.
- [ ] **Adım 5:** Derle, `ctest --test-dir <build> --output-on-failure` çalıştır. Beklenen: hepsi geçer.
- [ ] **Adım 6:** Commit: `feat: add values and SQL lexer`

### Görev 2: Parser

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
    std::unique_ptr<Expr> left, right;   // IsNull yalnızca left kullanır
};

struct CreateTableStmt { std::string table; std::vector<ColumnDef> columns; };
struct DropTableStmt { std::string table; };
struct InsertStmt { std::string table; std::vector<std::vector<Value>> rows; };
struct OrderBy { std::string column; bool descending = false; };
struct SelectStmt {
    std::string table;
    std::vector<std::string> columns;    // boşsa *
    bool countStar = false;
    std::unique_ptr<Expr> where;
    std::optional<OrderBy> orderBy;
    std::optional<int64_t> limit;
};
struct Assignment { std::string column; Value value; };
struct UpdateStmt { std::string table; std::vector<Assignment> assignments; std::unique_ptr<Expr> where; };
struct DeleteStmt { std::string table; std::unique_ptr<Expr> where; };
using Statement = std::variant<CreateTableStmt, DropTableStmt, InsertStmt, SelectStmt, UpdateStmt, DeleteStmt>;

Statement parse(std::string_view sql);   // tek komut, sondaki ';' isteğe bağlı
```

Kararlar: `AND`, `OR`'dan önce bağlanır. `SET` ve `VALUES` yalnızca sabit değer alır. `PRIMARY KEY` yalnızca `INTEGER` sütunda ve bir kez kullanılabilir. Tablo ve sütun adları küçük harfe çevrilir (yalnızca ASCII). Parantez derinliği en fazla 100'dür.

- [ ] **Adım 1:** Testleri yaz:

```cpp
auto s = std::get<SelectStmt>(parse("select ad from ogrenci where a=1 or b=2 and c=3 order by ad desc limit 5;"));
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
CHECK_THROWS_AS(parse("DROP TABLE t fazla"), DbError);
CHECK_THROWS_AS(parse("CREATE TABLE t (a TEXT PRIMARY KEY)"), DbError);
```

- [ ] **Adım 2:** Derle, tanımsız `parse` yüzünden başarısız olduğunu gör.
- [ ] **Adım 3:** `parse` fonksiyonunu özyinelemeli iniş yöntemiyle yaz. Hata mesajı konumu ve beklenen parçayı söyler.
- [ ] **Adım 4:** Testleri çalıştır. Beklenen: hepsi geçer.
- [ ] **Adım 5:** Commit: `feat: add SQL parser`

### Görev 3: Tablolar, INSERT ve SELECT

**Files:** Create: `src/expression.*`, `src/database.*`, `tests/database_test.cpp`

**Interfaces:** Consumes: `parse` ve AST türleri. Produces:

```cpp
using Row = std::vector<Value>;
enum class Truth { False, True, Unknown };
Truth evaluate(const Expr& e, const std::vector<ColumnDef>& columns, const Row& row);
// Bilinmeyen sütun veya uyumsuz tür varsa DbError; satır olmasa da çağrılır
void validateExpr(const Expr& e, const std::vector<ColumnDef>& columns);

struct Result { std::vector<std::string> columns; std::vector<Row> rows; int64_t affected = 0; };
class Database { public: Result execute(std::string_view sql); };
```

Kararlar: Satırlar `std::map<int64_t, Row>` içinde, birincil anahtara ya da otomatik artan numaraya göre durur. `NULL` ile karşılaştırma `Unknown` verir ve satır seçilmez. Birincil anahtar `NULL` olamaz. Tür dönüşümü yapılmaz. `ORDER BY` kararlıdır, `NULL` en öndedir.

- [ ] **Adım 1:** Testleri yaz. Her test `ogrenci (id INTEGER PRIMARY KEY, ad TEXT, puan INTEGER)` tablosu ve `(1,'Ayşe',90),(2,'Can',75),(3,'Ece',NULL)` satırlarıyla başlar:

```cpp
CHECK(db.execute("SELECT ad FROM ogrenci WHERE puan > 80").rows == std::vector<Row>{{"Ayşe"s}});
CHECK(db.execute("SELECT * FROM ogrenci WHERE puan = NULL").rows.empty());
CHECK(db.execute("SELECT id FROM ogrenci WHERE puan IS NULL").rows == std::vector<Row>{{int64_t{3}}});
CHECK(db.execute("SELECT COUNT(*) FROM ogrenci").rows[0][0] == Value{int64_t{3}});
CHECK(db.execute("SELECT id FROM ogrenci ORDER BY puan DESC LIMIT 1").rows[0][0] == Value{int64_t{1}});
CHECK_THROWS_AS(db.execute("INSERT INTO ogrenci VALUES (4,'Deniz',60),(1,'Tekrar',0)"), DbError);
CHECK(db.execute("SELECT COUNT(*) FROM ogrenci").rows[0][0] == Value{int64_t{3}});
CHECK_THROWS_AS(db.execute("INSERT INTO ogrenci VALUES ('x','y',1)"), DbError);
CHECK_THROWS_AS(db.execute("SELECT yok FROM ogrenci"), DbError);
CHECK_THROWS_AS(db.execute("SELECT * FROM ogrenci WHERE puan = 'x'"), DbError);
CHECK_THROWS_AS(db.execute("CREATE TABLE ogrenci (a TEXT)"), DbError);
```

- [ ] **Adım 2:** Derle ve başarısız olduğunu gör.
- [ ] **Adım 3:** `evaluate`, `validateExpr` ve `CREATE`, `DROP`, `INSERT`, `SELECT` kollarını yaz. `INSERT` önce bütün satırları doğrular, sonra ekler.
- [ ] **Adım 4:** Testleri çalıştır. Beklenen: hepsi geçer.
- [ ] **Adım 5:** Commit: `feat: execute CREATE, DROP, INSERT and SELECT`

### Görev 4: UPDATE ve DELETE

**Files:** Modify: `src/database.cpp`, `tests/database_test.cpp`

**Interfaces:** Consumes: `Database::execute`. Produces: aynı fonksiyonda `UpdateStmt` ve `DeleteStmt` desteği, `affected` etkilenen satır sayısıdır.

- [ ] **Adım 1:** Aynı başlangıç verisiyle testleri yaz (her satır grubu ayrı test):

```cpp
CHECK(db.execute("UPDATE ogrenci SET puan = 100 WHERE id = 2").affected == 1);
CHECK(db.execute("SELECT puan FROM ogrenci WHERE id = 2").rows[0][0] == Value{int64_t{100}});

CHECK_THROWS_AS(db.execute("UPDATE ogrenci SET id = 9"), DbError);
CHECK(db.execute("SELECT COUNT(*) FROM ogrenci WHERE id = 9").rows[0][0] == Value{int64_t{0}});

CHECK(db.execute("UPDATE ogrenci SET id = 9 WHERE id = 1").affected == 1);
CHECK(db.execute("SELECT ad FROM ogrenci WHERE id = 9").rows[0][0] == Value{"Ayşe"s});

CHECK(db.execute("DELETE FROM ogrenci WHERE puan < 80").affected == 1);
CHECK(db.execute("DELETE FROM ogrenci").affected == 2);
```

- [ ] **Adım 2:** Derle ve başarısız olduğunu gör.
- [ ] **Adım 3:** İki kolu yaz. `UPDATE` yeni satırları önce ayrı bir listede kurar, anahtar çakışması yoksa tabloya uygular.
- [ ] **Adım 4:** Testleri çalıştır. Beklenen: hepsi geçer.
- [ ] **Adım 5:** Commit: `feat: execute UPDATE and DELETE`

### Görev 5: Komut satırı

**Files:** Create: `src/splitter.*`, `src/console.*`, `src/main.cpp`, `tests/splitter_test.cpp`, `tests/smoke.sql`, `README.md`. Modify: `CMakeLists.txt`

**Interfaces:** Consumes: `Database`, `Result`, `toDisplay`. Produces:

```cpp
class StatementSplitter {
public:
    std::vector<std::string> feed(std::string_view line); // tamamlanan komutlar
    bool pending() const;                                  // yarım komut var mı
};
std::optional<std::string> readLine();  // UTF-8; giriş bitince boş
void setupConsole();
```

Kararlar: Komut `;` ile biter. Yarım komutta istem `   ...> ` olur. `.exit` çıkar. Hata `Hata: ...` diye yazılır ve döngü sürer. Giriş konsol değilse istem yazılmaz ve herhangi bir hata varsa çıkış kodu 1 olur. Windows konsolunda giriş `ReadConsoleW` ile okunup UTF-8'e çevrilir.

- [ ] **Adım 1:** Testleri yaz:

```cpp
StatementSplitter s;
CHECK(s.feed("SELECT 'a;b'; DROP TABLE t;").size() == 2);
CHECK(s.feed("SELECT *").empty());
CHECK(s.pending());
CHECK(s.feed("FROM t;").size() == 1);
CHECK_FALSE(s.pending());
CHECK(s.feed("INSERT INTO t VALUES ('O''Brien;');").size() == 1);
```

- [ ] **Adım 2:** Derle ve başarısız olduğunu gör.
- [ ] **Adım 3:** Bölücüyü, konsol katmanını ve `main` fonksiyonunu yaz. Çıktı sütunları ` | ` ile ayrılır, ilk satır sütun adlarıdır.
- [ ] **Adım 4:** `tests/smoke.sql` içinde tablo kur, `Ayşe` ve `İğdır` ekle, seç. Bunu CTest'e ekle, çıktıda iki adın da bulunduğunu denetle.
- [ ] **Adım 5:** Bütün testleri çalıştır, ardından programı gerçek bir konsolda açıp `Ayşe` yazarak dene.
- [ ] **Adım 6:** README'ye derleme adımlarını, örneği ve şimdiki sınırları yaz.
- [ ] **Adım 7:** Commit: `feat: add interactive SQL shell`

## Aşama sonu

Kod kullanıcıya veri akışı sırasıyla anlatılır (metin, parçalar, ağaç, sonuç) ve 5 mülakat sorusu sorulur. Sonra 2. aşamanın planı yazılır.
