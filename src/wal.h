#pragma once
#include <map>
#include <memory>
#include <vector>

#include "file.h"

constexpr size_t kPageSize = 4096;
using PageId = uint32_t;
struct Page {
    uint8_t bytes[kPageSize] = {};
};

// Write-ahead log: changed pages are written here BEFORE they reach the data file.
//
// Record: type (4) | page number (4) | checksum (8) | [page content (4096)]
// Each checksum also covers the previous one, so the chain breaks at the first damaged record.
class Wal {
public:
    explicit Wal(std::unique_ptr<File> file) : file_(std::move(file)) {}

    // Returns the final pages of the transactions whose commit record is intact.
    std::map<PageId, Page> recover();

    // Writes all pages and the commit record. Once it returns, the data is durable on disk.
    void commit(const std::vector<std::pair<PageId, const Page*>>& pages);
    void reset();
    uint64_t size() const { return end_; }

private:
    std::unique_ptr<File> file_;
    uint64_t end_ = 0;
    uint64_t checksum_ = kSeed;
    static constexpr uint64_t kSeed = 14695981039346656037ull;
};
