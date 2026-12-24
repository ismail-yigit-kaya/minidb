# MiniDB: Tasarım

Durum: onaylandı ve uygulandı (2026-12-24). "MiniDB" geçici addır.

## Amaç

Bir bilgisayar mühendisliği öğrencisinin CV'sinde duracak, C++ ile sıfırdan yazılmış küçük bir SQL veritabanı. Veri yapıları, dosya sistemi, bellek yönetimi ve hata toleransı bilgisini çalışan bir programla göstermeli.

**Çalışma biçimi (kullanıcının kararı):** Kodu Claude yazar. Her aşamadan sonra nasıl çalıştığını anlatır ve olası mülakat sorularını sorar.

## Hedefler

- Komut satırından SQL çalıştırmak, veriyi tek dosyada kalıcı tutmak
- İndeksle aramanın tam taramadan hızlı olduğunu ölçümle göstermek
- Çökmeden sonra onaylanmış (commit edilmiş) veriyi kaybetmemek ve bunu testle kanıtlamak
- C++'ı az bilen birinin okuyup anlatabileceği sadelikte kod

## Kapsam dışı

- Ağ sunucusu, kullanıcı ve yetki sistemi
- Aynı anda birden fazla bağlantı veya işlem (transaction)
- Tam SQL uyumluluğu: alt sorgu, GROUP BY, ALTER TABLE yok

**Başarısızlık sayılacak durum:** Program çalışsa bile sahibinin kodu mülakatta açıklayamaması.

## Yaklaşımlar

| Yaklaşım | Artısı | Eksisi |
|---|---|---|
| **A. Tablo da indeks de B+ ağacı (SQLite tarzı)** | Tek veri yapısı iki işi görür, parça sayısı az | Ağaç kodu en baştan sağlam olmalı |
| B. Ayrı veri dosyası + B+ ağacı indeksi (PostgreSQL tarzı) | Ders kitaplarına yakın | İki ayrı depolama yapısı gerekir |
| C. LSM ağacı (RocksDB tarzı) | Yazma hızı yüksek | Arka planda birleştirme gerekir, SQL tarafı gölgede kalır |

**Seçim: A.** Claude'un seçimidir. En az parçayla en çok kavramı gösterir ve SQLite ile karşılaştırarak anlatması kolaydır.

## Kullanım örneği

```
minidb> CREATE TABLE ogrenci (id INTEGER PRIMARY KEY, ad TEXT, puan INTEGER);
minidb> INSERT INTO ogrenci VALUES (1, 'Ayşe', 90), (2, 'Can', 75);
minidb> SELECT ad FROM ogrenci WHERE puan > 80;
Ayşe
minidb> EXPLAIN SELECT * FROM ogrenci WHERE id = 1;
PRIMARY KEY SEARCH ogrenci (id = 1)
```

## Mimari

```
SQL metni -> Lexer -> Parser -> Planlayıcı -> Yürütücü
                                                |
                                             B+ ağacı
                                                |
                                      Pager (sayfa önbelleği)
                                         |            |
                                    veri dosyası   WAL dosyası
```

Her katman yalnızca altındakini kullanır ve tek başına test edilir.

### SQL kapsamı

- `CREATE TABLE`, `DROP TABLE`, `CREATE INDEX`
- `INSERT`, `UPDATE`, `DELETE`
- `SELECT`: `WHERE` (karşılaştırma, `AND`, `OR`, `IS NULL`), `ORDER BY`, `LIMIT`, `COUNT(*)`, iki tablolu `INNER JOIN`
- `BEGIN`, `COMMIT`, `ROLLBACK`, `EXPLAIN`
- Türler: `INTEGER` (64 bit), `TEXT` (UTF-8), `NULL`. Metinler bayt sırasına göre karşılaştırılır.

`BEGIN` yoksa her komut kendi işlemidir. Hata veren komut hiçbir değişiklik bırakmaz. Açık bir işlem içinde hata olursa bütün işlem geri alınır.

### B+ ağacı

- Tablo ağacının anahtarı 64 bit tamsayıdır: varsa `INTEGER PRIMARY KEY`, yoksa otomatik satır numarası.
- İkincil indeksin anahtarı `(değer, satır anahtarı)` ikilisidir, böylece tekrar eden değerler desteklenir.
- Yapraklar birbirine bağlıdır, aralık taraması bu bağları izler.
- Kodlanmış satır ve indeks anahtarı en fazla 900 bayttır, fazlası anlaşılır bir hatayla reddedilir. Taşma sayfası yoktur.
- Silmede yalnızca tamamen boşalan sayfalar serbest listeye döner. Az dolu sayfalar birleştirilmez, README'de sınırlama olarak yazılır.

### Pager

- Sayfa boyutu 4096 bayttır. İlk sayfa format sürümünü, serbest listeyi ve katalog kökünü tutar.
- Önbellek LRU ile çalışır.
- Onaylanmamış değişiklik diske yazılmaz. Bir sayfa işlem içinde ilk kez değişirken eski hali bellekte saklanır, `ROLLBACK` onu geri koyar.
- Bunun bedeli: bir işlemin değiştirdiği sayfalar önbelleğe sığmalıdır. Sığmazsa işlem hatayla geri alınır.
- Dosya kilidi ikinci bir sürecin aynı veritabanını açmasını engeller.

### WAL ve kurtarma

1. `COMMIT`, değişen sayfaların tam halini sağlama toplamlarıyla WAL'a ekler, sonuna onay kaydı koyar ve diske zorlar (Windows `FlushFileBuffers`, Linux `fsync`). Komut ancak bundan sonra başarılı döner.
2. Onaylanmış sayfalar veri dosyasına sonradan yazılabilir, WAL kopyası o sırada durur.
3. Checkpoint, açık işlem yokken bütün onaylanmış sayfaları veri dosyasına yazar, dosyayı diske zorlar ve ancak ondan sonra WAL'ı sıfırlar.
4. Açılışta WAL baştan okunur. Onay kaydı tam olan işlemler uygulanır, ilk bozuk veya yarım kayıtta durulur.

### Planlayıcı

Kural tabanlıdır: birincil anahtar koşulu varsa ağaçta arama, indeksli sütunda koşul varsa indeks, yoksa tam tarama. `OR` içeren koşullarda tam tarama yapılır. `JOIN` iç içe döngüdür, sağ tabloda uygun anahtar varsa onu kullanır.

## Test ve kanıt

- Her katman için birim testleri
- B+ ağacında rastgele işlemler, `std::map` ile karşılaştırma
- WAL'ı her bayt konumundan kesip yeniden açma: sonuç her zaman onaylanmış bir durum olmalı
- Yazma ve diske zorlama hatalarını taklit eden sahte dosya katmanı
- Yazma sırasında süreci zorla kapatan demo. Bu elektrik kesintisini tek başına kanıtlamaz, o yüzden üstteki iki test de gereklidir.
- Ölçümler: indeksli arama ile tam tarama, ayrıca aynı dayanıklılık ayarıyla SQLite. CV'ye yalnızca ölçülmüş sayılar girer.

## Araçlar

C++20, CMake, MSVC ve GCC. Testlerde doctest. GitHub Actions ile Windows ve Linux derlemesi. Veritabanının kendisi dış kütüphane kullanmaz.

**Ön koşul:** Bu bilgisayardaki Visual Studio Build Tools kurulumu yarım. Windows SDK ve CMake eklenmeli, kurulum öncesinde ayrıca izin istenir.

## Aşamalar

Her aşama çalışan bir program, geçen testler ve kısa bir anlatımla biter.

1. SQL ayrıştırıcı ve bellekte çalışan tablolar
2. Pager ve B+ ağacı, verinin diske taşınması
3. İşlemler, WAL ve çökme kurtarması
4. İkincil indeksler, planlayıcı, `EXPLAIN`, `JOIN`
5. Ölçümler, README, CI ve çökme demosu

3. aşamanın sonunda proje CV'ye konabilir durumdadır.

## Uygulayana bırakılanlar

Sınıf ve dosya adları, sayfa içi bayt düzeni, önbelleğin varsayılan boyutu, hata mesajları, checkpoint sıklığı.
