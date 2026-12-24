#include <doctest/doctest.h>

#include <map>
#include <random>

#include "btree.h"
#include "encoding.h"
#include "error.h"
using namespace std::string_literals;

static std::unique_ptr<Pager> memoryPager(size_t cachePages = 64) {
    return std::make_unique<Pager>(std::make_unique<MemoryFile>(), std::make_unique<MemoryFile>(),
                                   PagerOptions{cachePages, 64 * 1024});
}

TEST_CASE("anahtar kodlaması değerlerin sırasını korur") {
    const std::vector<Value> values = {Value{},      int64_t{INT64_MIN}, int64_t{-1}, int64_t{0},
                                       int64_t{255}, int64_t{256},       INT64_MAX,   ""s,
                                       "\0"s,        "\0a"s,             "a"s,        "a\0"s,
                                       "ab"s,        "b"s,               "ç"s};
    for (size_t i = 0; i < values.size(); i++)
        for (size_t j = 0; j < values.size(); j++) {
            const int expected = compareValues(values[i], values[j]);
            const int c = encodeKey(values[i]).compare(encodeKey(values[j]));
            CHECK((c < 0 ? -1 : c > 0) == expected);
        }
    CHECK(decodeRow(encodeRow(values)) == values);
    CHECK_THROWS_AS(decodeRow("\x02\xFF\xFF\xFF\xFF"s), DbError);
}

TEST_CASE("pager: rollback eski hali geri getirir") {
    auto pager = memoryPager();
    pager->begin();
    const PageId id = pager->allocate();
    pager->write(id)->bytes[100] = 7;
    pager->commit();
    pager->begin();
    pager->write(id)->bytes[100] = 9;
    pager->allocate();
    pager->rollback();
    CHECK(pager->read(id)->bytes[100] == 7);
    CHECK(pager->pageCount() == 2);
}

TEST_CASE("pager: önbellekten büyük işlem hata verir, geri alınabilir") {
    auto pager = memoryPager(8);
    pager->begin();
    CHECK_THROWS_AS([&] { for (int i = 0; i < 20; i++) pager->allocate(); }(), DbError);
    pager->rollback();
    CHECK(pager->pageCount() == 1);
}

TEST_CASE("btree: std::map ile rastgele karşılaştırma") {
    for (unsigned seed = 1; seed <= 6; seed++) {
        CAPTURE(seed);
        std::mt19937 random(seed);
        auto pager = memoryPager();
        pager->begin();
        BTree tree(*pager, BTree::create(*pager));
        pager->commit();
        std::map<std::string, std::string> model;
        const size_t maxKey = seed % 2 ? 12 : 400;  // büyük anahtarlar ağacı derinleştirir

        for (int step = 0; step < 6000; step++) {
            // İlk yarıda çoğunlukla ekle, sonra çoğunlukla sil: sayfalar hem bölünür hem boşalır.
            const bool insert = random() % 10 < (step < 3000 ? 8u : 1u);
            std::string key = std::to_string(random() % 1500);
            key.resize(std::max(key.size(), key.size() * maxKey / 12), 'x');
            pager->begin();
            const bool undo = random() % 8 == 0;
            if (insert) {
                const std::string value(random() % (kMaxEntry - key.size()), 'v');
                tree.put(key, value);
                if (!undo) model[key] = value;
            } else {
                // Silinecek anahtar çoğunlukla gerçekten var olsun.
                const auto it = model.lower_bound(key);
                if (it != model.end()) key = it->first;
                CHECK(tree.remove(key) == (model.count(key) > 0));
                if (!undo) model.erase(key);
            }
            if (undo) pager->rollback();
            else pager->commit();
            if (step % 500 == 499) {
                size_t pages = 1;  // başlık sayfası
                tree.check([&](PageId) { pages++; });
                CHECK(pages + pager->freePages().size() == pager->pageCount());  // sızan sayfa yok
                auto cursor = tree.first();
                bool same = true;
                for (const auto& [k, v] : model) {
                    same = same && cursor.valid() && cursor.key() == k && cursor.value() == v;
                    if (!same) break;
                    cursor.next();
                }
                CHECK(same);
                CHECK_FALSE(cursor.valid());
                CHECK(tree.lastKey() == (model.empty() ? std::nullopt : std::optional(model.rbegin()->first)));
            }
        }
        pager->begin();
        while (!model.empty()) {
            CHECK(tree.remove(model.begin()->first));
            model.erase(model.begin());
        }
        tree.check([](PageId) {});
        CHECK_FALSE(tree.first().valid());
        CHECK(pager->freePages().size() + 2 == pager->pageCount());
        pager->commit();
    }
}

TEST_CASE("btree: artan sırayla ekleme sayfaları dolu tutar") {
    auto pager = memoryPager(4096);
    pager->begin();
    BTree tree(*pager, BTree::create(*pager));
    for (int i = 0; i < 20000; i++) tree.put(encodeRowId(i), "0123456789");
    pager->commit();
    tree.check([](PageId) {});
    CHECK(pager->pageCount() < 20000 / 160);
    CHECK(tree.get(encodeRowId(12345)) == "0123456789");
    CHECK_FALSE(tree.get(encodeRowId(20000)));
    CHECK_THROWS_AS(tree.put(std::string(901, 'a'), ""), DbError);
}
