#pragma once
#include <list>
#include <memory>
#include <unordered_map>
#include <vector>

#include "wal.h"

struct PagerOptions {
    size_t cachePages = 8192;                   // 32 MB
    uint64_t checkpointBytes = 4 * 1024 * 1024;  // WAL bu boyutu geçince checkpoint yapılır
};

// Dosyayı 4096 baytlık sayfalar olarak sunar: önbellek, işlem (transaction) ve kurtarma burada.
//
// Sayfa 0 (başlık): imza (8) | sürüm (4) | sayfa sayısı (4) | serbest liste başı (4) | katalog kökü (4)
class Pager {
public:
    Pager(std::unique_ptr<File> data, std::unique_ptr<File> wal, PagerOptions options = {});
    ~Pager();

    // Dönen işaretçi yaşadıkça sayfa önbellekten atılmaz.
    std::shared_ptr<const Page> read(PageId id);
    std::shared_ptr<Page> write(PageId id);  // yalnızca işlem içinde
    PageId allocate();                       // içi sıfır olan bir sayfa ayırır
    void release(PageId id);                 // sayfayı serbest listeye koyar

    void begin();
    void commit();
    void rollback();
    void checkpoint();
    bool inTransaction() const { return inTransaction_; }
    bool failed() const { return failed_; }

    uint32_t pageCount();
    PageId catalogRoot();
    void setCatalogRoot(PageId root);
    std::vector<PageId> freePages();

private:
    struct Frame {
        std::shared_ptr<Page> page;
        std::unique_ptr<Page> before;  // işlemden önceki hali, ROLLBACK için
        bool changed = false;          // açık işlemde değişti, veri dosyasına yazılamaz
        bool unsaved = false;          // onaylı, WAL'da var, veri dosyasında henüz yok
        std::list<PageId>::iterator recent;
    };

    std::unique_ptr<File> data_;
    Wal wal_;
    PagerOptions options_;
    std::unordered_map<PageId, Frame> frames_;
    std::list<PageId> recent_;  // LRU: en son kullanılan önde
    std::vector<PageId> changed_;
    bool inTransaction_ = false;
    bool failed_ = false;

    Frame& frame(PageId id, bool fresh);
    void makeRoom();
    void writeBack(PageId id, Frame& f);
    void checkUsable() const;
    void open();
};
