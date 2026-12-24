#pragma once
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "pager.h"

constexpr size_t kMaxEntry = 900;  // anahtar + değer sınırı; bir sayfaya en az 4 kayıt sığar

// Bayt dizisi anahtarları sıralı tutan B+ ağacı. Hem tablolar hem indeksler bunu kullanır.
//
// Sayfa: tür (1) | boş (1) | kayıt sayısı (2) | bağ (4) | kayıt konumları (2'şer) | kayıtlar
// Kayıt: anahtar boyu (2) | değer boyu (2) | anahtar | değer
// Yaprakta bağ = sağdaki yaprak. İç düğümde bağ = en soldaki çocuk, değer = çocuğun sayfa numarası;
// bir kaydın çocuğunda o kaydın anahtarına eşit veya ondan büyük anahtarlar bulunur.
class BTree {
public:
    static PageId create(Pager& pager);
    BTree(Pager& pager, PageId root) : pager_(pager), root_(root) {}

    void put(std::string_view key, std::string_view value);  // varsa üzerine yazar
    bool remove(std::string_view key);
    std::optional<std::string> get(std::string_view key);
    std::optional<std::string> lastKey();
    void destroy();  // bütün sayfaları serbest bırakır

    // Ağacın kurallarını denetler, kullandığı her sayfayı bildirir. Bozuksa DbError fırlatır.
    void check(const std::function<void(PageId)>& onPage);

    // Sıralı gezinti. Gezerken ağacı değiştirmeyin.
    class Cursor {
    public:
        bool valid() const { return page_ != nullptr; }
        std::string_view key() const;
        std::string_view value() const;
        void next();

    private:
        friend class BTree;
        Pager* pager_ = nullptr;
        std::shared_ptr<const Page> page_;
        size_t index_ = 0;
        void skipToEntry();
    };
    Cursor seek(std::string_view key);  // anahtarı >= key olan ilk kayıt
    Cursor first() { return seek({}); }

private:
    struct Step { PageId page; size_t child; };
    Pager& pager_;
    PageId root_;

    PageId descend(std::string_view key, std::vector<Step>* path);
    void unlinkEmptyLeaf(PageId leaf, PageId next, std::vector<Step> path);
    void checkNode(PageId id, int depth, const std::string* low, const std::string* high, int& leafDepth,
                   std::vector<PageId>& leaves, const std::function<void(PageId)>& onPage);
};
