#pragma once
#include <list>
#include <memory>
#include <unordered_map>
#include <vector>

#include "wal.h"

struct PagerOptions {
    size_t cachePages = 8192;                   // 32 MB
    uint64_t checkpointBytes = 4 * 1024 * 1024;  // a checkpoint runs once the WAL exceeds this size
};

// Presents the file as 4096-byte pages and handles caching, transactions and recovery.
//
// Page 0 (header): magic (8) | version (4) | page count (4) | free list head (4) | catalog root (4)
class Pager {
public:
    Pager(std::unique_ptr<File> data, std::unique_ptr<File> wal, PagerOptions options = {});
    ~Pager();

    // The page is not evicted from the cache while the returned pointer is alive.
    std::shared_ptr<const Page> read(PageId id);
    std::shared_ptr<Page> write(PageId id);  // only inside a transaction
    PageId allocate();                       // allocates a zero-filled page
    void release(PageId id);                 // puts the page on the free list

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
        std::unique_ptr<Page> before;  // content before the transaction, for ROLLBACK
        bool changed = false;          // changed by the open transaction, must not reach the data file
        bool unsaved = false;          // committed and in the WAL, but not yet in the data file
        std::list<PageId>::iterator recent;
    };

    std::unique_ptr<File> data_;
    Wal wal_;
    PagerOptions options_;
    std::unordered_map<PageId, Frame> frames_;
    std::list<PageId> recent_;  // LRU: most recently used first
    std::vector<PageId> changed_;
    bool inTransaction_ = false;
    bool failed_ = false;

    Frame& frame(PageId id, bool fresh);
    void makeRoom();
    void writeBack(PageId id, Frame& f);
    void checkUsable() const;
    void open();
};
