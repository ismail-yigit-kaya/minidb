# MiniDB

C++20 ile sıfırdan yazılmış küçük bir SQL veritabanı. Dış kütüphane kullanmaz: SQL ayrıştırıcı, B+ ağacı, sayfa önbelleği ve çökme kurtarması bu depodadır.

```
minidb> CREATE TABLE ogrenci (id INTEGER PRIMARY KEY, ad TEXT, puan INTEGER);
Tamam
minidb> INSERT INTO ogrenci VALUES (1, 'Ayşe', 90), (2, 'Can', 75);
2 satır etkilendi
minidb> SELECT ad FROM ogrenci WHERE puan > 80;
ad
Ayşe
minidb> EXPLAIN SELECT * FROM ogrenci WHERE id = 1;
plan
PRIMARY KEY SEARCH ogrenci (id = 1)
```

## Özellikler

- `CREATE TABLE`, `CREATE INDEX`, `DROP TABLE`, `INSERT`, `UPDATE`, `DELETE`
- `SELECT`: `WHERE`, `AND`/`OR`, `IS NULL`, `ORDER BY`, `LIMIT`, `COUNT(*)`, iki tablolu `INNER JOIN`
- `BEGIN`, `COMMIT`, `ROLLBACK`; hata veren komut hiçbir değişiklik bırakmaz
- Write-ahead log ile çökme kurtarması
- Birincil anahtarı ve indeksleri kullanan planlayıcı, `EXPLAIN`

## Mimari

```
SQL metni -> Lexer -> Parser -> Planlayıcı -> Yürütücü (database.cpp)
                                                 |
                                              B+ ağacı (btree.cpp)
                                                 |
                                       Sayfa önbelleği (pager.cpp)
                                          |                |
                                     veri dosyası     WAL (wal.cpp)
```

Ayrıntılı anlatım: [docs/anlatim.md](docs/anlatim.md)

## Derleme

CMake 3.20+ ve C++20 destekleyen bir derleyici gerekir.

```
cmake -S . -B build
cmake --build build --config Release
ctest --test-dir build -C Release --output-on-failure
```

Windows'ta klasör yolunda Türkçe harf varsa `nmake` çalışmaz. "x64 Native Tools" komut istemini açıp ilk komuta `-G Ninja -DCMAKE_BUILD_TYPE=Release` ekleyin.

Çalıştırma: `minidb okul.db`. Dosya verilmezse veriler yalnızca bellekte tutulur. `.check` veritabanını denetler, `.exit` çıkar.

## Dayanıklılık nasıl test ediliyor?

- Sahte bir disk her yazma ve `fsync` işlemini kaydeder. Testler **her işlemden sonra** elektrik kesilmiş gibi yapar: sync edilmemiş yazmalar kaybolur, yarım kalır veya aradaki bir sektörü eksik yazılır. Veritabanı her seferinde onaylanmış bir duruma dönmek zorundadır.
- WAL baytları tek tek bozulur, bozuk işlem uygulanmamalıdır.
- `tools/crash_demo.py`, veri yazılırken gerçek programı zorla kapatır ve onaylanan satırların hepsini arar:

```
python tools/crash_demo.py <minidb programı>
```

## Ölçümler

100.000 satırlık tablo, saniyedeki işlem sayısı. Üç koşunun ortancası; Intel i7-12650H, Ubuntu (WSL2), GCC 15 `-O2`.

| İş | MiniDB | SQLite 3.46 (Python'dan) |
|---|---|---|
| Birincil anahtarla arama | 716.000 | 289.000 |
| İndeksle arama | 556.000 | 225.000 |
| Tam tarama | 164 | 534 |
| Tek işlemde toplu ekleme | 419.000 | 517.000 |
| Her satırda ayrı `COMMIT` | 442 | 815 |

- MiniDB'de indeksle arama, aynı sorgunun tam taramasından yaklaşık **3.400 kat** hızlıdır.
- Arama satırlarından "SQLite'tan hızlı" sonucu çıkmaz: SQLite Python üzerinden çağrıldığı için her sorguya Python maliyeti eklenir. SQLite bu maliyete rağmen tam taramada yaklaşık 3, tekli `COMMIT`'te yaklaşık 2 kat hızlıdır.
- İkisi de her `COMMIT`'i diske zorlar (SQLite: WAL kipi, `synchronous=FULL`).

Yeniden ölçmek için: `minidb_bench <klasör>` ve `python bench/sqlite_compare.py <klasör>`.

## Sınırlar

- Aynı anda tek süreç ve tek işlem çalışır, ağ sunucusu yoktur.
- Bir satır (anahtarıyla) en fazla 900 bayttır.
- Bir işlemin değiştirdiği sayfalar 32 MB'lık önbelleğe sığmalıdır. Bu, çok büyük tabloda `CREATE INDEX`, `DROP TABLE` ve koşulsuz `DELETE` için de geçerlidir.
- Silmede yalnızca tamamen boşalan sayfalar geri kazanılır, az dolu sayfalar birleştirilmez.
- `GROUP BY`, alt sorgu ve `ALTER TABLE` yoktur.
