# MiniDB nasıl çalışıyor?

Bu belge projeyi mülakatta anlatabilmen için. Kodu bu sırayla okumanı öneririm.

## 1. SQL metni nasıl komuta dönüşür?

`SELECT ad FROM ogrenci WHERE puan > 80` yalnızca bir metindir.

1. **Lexer** (`lexer.cpp`) onu parçalara ayırır: `SELECT`, `ad`, `FROM`, ..., `>`, `80`.
2. **Parser** (`parser.cpp`) parçaların sırasını dil kurallarıyla karşılaştırıp bir yapı kurar. Her kural bir fonksiyondur; buna özyinelemeli iniş denir. `orExpr`, `andExpr`'i çağırdığı için `AND` önce bağlanır.

## 2. Veri diskte nasıl durur?

Dosya 4096 baytlık **sayfalardan** oluşur. Her tablo ve her indeks bir **B+ ağacıdır** (`btree.cpp`):

- Satırlar yalnızca yapraklardadır ve anahtara göre sıralıdır.
- İç düğümler "şu anahtardan büyükse şu çocuğa git" bilgisini tutar.
- Yapraklar birbirine bağlıdır, aralık sorgusu bağları izler.
- Sayfa dolunca ikiye bölünür, ortadaki anahtar üst düğüme çıkar. Kök bölününce ağaç bir kat uzar. Bu yüzden bütün yapraklar hep aynı derinliktedir.

**Neden ikili ağaç değil?** Diskten bir sayfa okumak pahalıdır. B+ ağacında bir düğümün yüzlerce çocuğu olabilir, yüz bin satıra birkaç sayfa okuyarak ulaşılır.

İndeksin anahtarı `(değer, satır numarası)` ikilisidir. İndeks satır numarasını verir, satır tablodan ayrıca okunur. Sayılar ve metinler, bayt karşılaştırması doğru sırayı verecek şekilde kodlanır (`encoding.cpp`).

## 3. Elektrik kesilirse ne olur?

Asıl fikir **write-ahead log**: değişiklik önce günlüğe, sonra veri dosyasına yazılır.

1. İşlem sürerken değişen sayfalar yalnızca bellektedir. `ROLLBACK` eski kopyaları geri koyar.
2. `COMMIT`, sayfaların yeni halini ve bir onay kaydını WAL'a yazar, `fsync` ile diske zorlar. Ancak bundan sonra "tamam" der.
3. Sayfalar veri dosyasına daha sonra, **checkpoint** sırasında taşınır.
4. Açılışta WAL okunur. Onay kaydı ve sağlama toplamları tam olan işlemler uygulanır, yarım kalan atılır.

Sıra çok önemlidir: checkpoint, veri dosyası `fsync` edilmeden WAL'ı silerse ve o anda elektrik giderse veri kaybolur. Testler bunu bilerek bozup yakalandığını doğruladı.

## 4. Sorgu nasıl hızlanır?

Planlayıcı (`planner.cpp`) `AND` ile bağlı koşullara bakar. Eşitlik aralıktan, birincil anahtar indeksten iyidir; hiçbiri yoksa bütün tablo taranır. Seçilen yol yalnızca aday satırları azaltır, `WHERE` her satırda yine hesaplanır. Böylece planlayıcı hatası yanlış satır döndüremez, yalnızca eksik satır riski kalır; onu da indeksli ve indekssiz tabloyu karşılaştıran rastgele test denetler.

`JOIN` iç içe döngüdür: soldaki her satır için sağda eşleşen aranır, uygun anahtar varsa ağaçtan bulunur.

## Mülakat soruları

**1. B ağacı ile B+ ağacı arasındaki fark ne?**
B+ ağacında değerler yalnızca yapraklardadır. İç düğümlere daha çok anahtar sığar, ağaç alçalır, sıralı gezinti yaprak bağlarıyla yapılır.

**2. Neden veriyi doğrudan veri dosyasına yazmıyorsun?**
Bir işlem birçok sayfayı değiştirebilir ve disk bunları tek seferde yazmaz. Yarıda kesilirse dosya bozulur. WAL'da ise tek bir onay kaydı her şeyi geçerli ya da geçersiz kılar.

**3. `write` çağrısı dönünce veri diskte değil mi?**
Hayır, işletim sisteminin önbelleğinde olabilir. Kalıcılık için `fsync` (Windows'ta `FlushFileBuffers`) gerekir.

**4. Kurtarma sırasında da elektrik giderse?**
WAL, veri dosyası kalıcı olana kadar silinmez. Kurtarma baştan yapılır ve aynı sayfaları yeniden yazmak sonucu değiştirmez.

**5. `fsync` hata verirse neden veritabanını kapatıyorsun?**
Verinin diske ulaşıp ulaşmadığı artık bilinemez. Yeniden denemek yanlış güven verir. Yeniden açılışta WAL'ın içeriği karar verir.

**6. `puan = NULL` neden hiçbir satır bulmuyor?**
SQL üç değerli mantık kullanır: `NULL` ile karşılaştırma "bilinmiyor" verir, `WHERE` yalnızca "doğru" olanı alır. Doğrusu `IS NULL`.

**7. İndeks her zaman iyi mi?**
Hayır. Her ekleme ve silmede o da güncellenir, yer kaplar. Satırların çoğunu seçen sorguda da her satır için ayrıca tabloya gitmek tam taramadan yavaş olabilir.

**8. Çok kullanıcılı yapmak istesen ne değişirdi?**
Okuyanların tutarlı bir görüntü görmesi için kilitler ya da sayfa sürümleri (MVCC) gerekirdi. SQLite'ın WAL kipi, okuyana WAL'ın belli bir noktasına kadar olan halini gösterir; buradan başlanabilir.

**9. En zayıf noktaları neler?**
Tek işlem, önbelleğe sığması gereken değişiklikler, birleştirilmeyen az dolu sayfalar ve istatistik kullanmayan planlayıcı.

**10. Yapay zekâ kullandın mı?**
Kodun yazımında yapay zekâdan yararlandığını açıkça söyle. Ardından bir tasarım kararını kendi cümlelerinle anlat, örneğin checkpoint sırasını.
