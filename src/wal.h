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

// Write-ahead log: değişen sayfalar veri dosyasından ÖNCE buraya yazılır.
//
// Kayıt: tür (4) | sayfa no (4) | sağlama toplamı (8) | [sayfa içeriği (4096)]
// Her toplam bir öncekini de kapsar, böylece zincir ilk bozuk kayıtta kopar.
class Wal {
public:
    explicit Wal(std::unique_ptr<File> file) : file_(std::move(file)) {}

    // Onay kaydı tam olan işlemlerin sayfalarını (son halleriyle) verir.
    std::map<PageId, Page> recover();

    // Bütün sayfaları ve onay kaydını yazar. Dönerse veri diskte kalıcıdır.
    void commit(const std::vector<std::pair<PageId, const Page*>>& pages);
    void reset();
    uint64_t size() const { return end_; }

private:
    std::unique_ptr<File> file_;
    uint64_t end_ = 0;
    uint64_t checksum_ = kSeed;
    static constexpr uint64_t kSeed = 14695981039346656037ull;
};
