#include "pager.h"

#include <cstring>

#include "bytes.h"
#include "error.h"

namespace {
constexpr char kMagic[] = "MiniDB\r\n";  // 8 bayt
constexpr uint32_t kVersion = 1;
constexpr size_t kVersionAt = 8, kPageCountAt = 12, kFreeHeadAt = 16, kCatalogAt = 20;
constexpr uint8_t kFreePage = 3;  // 1 ve 2'yi B+ ağacı kullanır
}  // namespace

Pager::Pager(std::unique_ptr<File> data, std::unique_ptr<File> wal, PagerOptions options)
    : data_(std::move(data)), wal_(std::move(wal)), options_(options) {
    open();
}

Pager::~Pager() {
    try {
        if (inTransaction_) rollback();
        if (!failed_) checkpoint();
    } catch (...) {
        // Sorun değil: onaylı veri WAL'da duruyor, sonraki açılış kurtarır.
    }
}

void Pager::open() {
    // Kurtarma: onaylı sayfaları veri dosyasına yaz. Yarıda kesilirse baştan yapmak zararsızdır.
    const auto recovered = wal_.recover();
    if (!recovered.empty()) {
        for (const auto& [id, page] : recovered)
            data_->write(static_cast<uint64_t>(id) * kPageSize, page.bytes, kPageSize);
        data_->sync();
    }
    const bool isNew = data_->size() == 0;
    if (!isNew) {
        // WAL'ı sıfırlamadan önce bunun gerçekten bizim dosyamız olduğuna bak.
        uint8_t header[kPageSize];
        if (data_->size() < kPageSize) throw DbError("bu dosya bir MiniDB veritabanı değil");
        data_->read(0, header, kPageSize);
        if (std::memcmp(header, kMagic, 8) != 0) throw DbError("bu dosya bir MiniDB veritabanı değil");
        if (getU32(header + kVersionAt) != kVersion) throw DbError("desteklenmeyen dosya sürümü");
    }
    wal_.reset();
    if (isNew) {
        begin();
        Frame& f = frame(0, true);
        f.changed = true;
        changed_.push_back(0);
        std::memcpy(f.page->bytes, kMagic, 8);
        putU32(f.page->bytes + kVersionAt, kVersion);
        putU32(f.page->bytes + kPageCountAt, 1);
        commit();
    }
}

void Pager::checkUsable() const {
    if (failed_) throw DbError("önceki disk hatası yüzünden veritabanı kapalı, yeniden açın");
}

void Pager::writeBack(PageId id, Frame& f) {
    data_->write(static_cast<uint64_t>(id) * kPageSize, f.page->bytes, kPageSize);
    f.unsaved = false;
}

// Önbellek doluysa en uzun süredir kullanılmayan uygun sayfayı atar.
void Pager::makeRoom() {
    if (frames_.size() < options_.cachePages) return;
    for (auto it = recent_.rbegin(); it != recent_.rend(); ++it) {
        const PageId id = *it;
        Frame& f = frames_.at(id);
        if (f.changed || f.page.use_count() > 1) continue;
        if (f.unsaved) writeBack(id, f);  // güvenli: aynı içerik WAL'da zaten kalıcı
        recent_.erase(f.recent);
        frames_.erase(id);
        return;
    }
    throw DbError("işlem önbelleğe sığmıyor, daha küçük parçalara bölün");
}

Pager::Frame& Pager::frame(PageId id, bool fresh) {
    const auto found = frames_.find(id);
    if (found != frames_.end()) {
        recent_.splice(recent_.begin(), recent_, found->second.recent);
        return found->second;
    }
    makeRoom();
    auto page = std::make_shared<Page>();
    if (!fresh) data_->read(static_cast<uint64_t>(id) * kPageSize, page->bytes, kPageSize);
    recent_.push_front(id);
    Frame& f = frames_[id];
    f.page = std::move(page);
    f.recent = recent_.begin();
    return f;
}

std::shared_ptr<const Page> Pager::read(PageId id) {
    checkUsable();
    return frame(id, false).page;
}

std::shared_ptr<Page> Pager::write(PageId id) {
    checkUsable();
    if (!inTransaction_) throw DbError("işlem dışında yazma");
    Frame& f = frame(id, false);
    if (!f.changed) {
        f.before = std::make_unique<Page>(*f.page);
        changed_.push_back(id);
        f.changed = true;
    }
    return f.page;
}

PageId Pager::allocate() {
    const auto header = write(0);
    const PageId reused = getU32(header->bytes + kFreeHeadAt);
    if (reused != 0) {
        const auto page = write(reused);
        if (page->bytes[0] != kFreePage) throw DbError("veritabanı bozuk: serbest liste");
        putU32(header->bytes + kFreeHeadAt, getU32(page->bytes + 4));
        *page = Page{};
        return reused;
    }
    const PageId id = getU32(header->bytes + kPageCountAt);
    if (id == UINT32_MAX) throw DbError("veritabanı en büyük boyuta ulaştı");
    Frame& f = frame(id, true);
    changed_.push_back(id);
    f.changed = true;  // before boş kalır: işlemden önce bu sayfa yoktu
    putU32(header->bytes + kPageCountAt, id + 1);
    return id;
}

void Pager::release(PageId id) {
    const auto header = write(0);
    const auto page = write(id);
    *page = Page{};
    page->bytes[0] = kFreePage;
    putU32(page->bytes + 4, getU32(header->bytes + kFreeHeadAt));
    putU32(header->bytes + kFreeHeadAt, id);
}

void Pager::begin() {
    checkUsable();
    if (inTransaction_) throw DbError("zaten açık bir işlem var");
    inTransaction_ = true;
}

void Pager::commit() {
    checkUsable();
    if (!inTransaction_) throw DbError("açık işlem yok");
    if (!changed_.empty()) {
        std::vector<std::pair<PageId, const Page*>> pages;
        for (PageId id : changed_) pages.push_back({id, frames_.at(id).page.get()});
        try {
            wal_.commit(pages);
        } catch (const std::exception& error) {
            // Kaydın diske ulaşıp ulaşmadığını bilemeyiz. Yeniden açılışta WAL karar verir.
            failed_ = true;
            throw DbError(std::string("COMMIT sonucu belirsiz, veritabanını yeniden açıp kontrol edin: ") +
                          error.what());
        }
        for (PageId id : changed_) {
            Frame& f = frames_.at(id);
            f.before.reset();
            f.changed = false;
            f.unsaved = true;
        }
        changed_.clear();
    }
    inTransaction_ = false;
    if (wal_.size() >= options_.checkpointBytes) {
        try {
            checkpoint();
        } catch (...) {
            // İşlem kalıcı oldu, bu yüzden COMMIT başarılı sayılır; sonraki komutlar durdurulur.
            failed_ = true;
        }
    }
}

void Pager::rollback() {
    for (PageId id : changed_) {
        const auto found = frames_.find(id);
        Frame& f = found->second;
        if (f.before) {
            *f.page = *f.before;
            f.before.reset();
            f.changed = false;
        } else {
            recent_.erase(f.recent);
            frames_.erase(found);
        }
    }
    changed_.clear();
    inTransaction_ = false;
}

void Pager::checkpoint() {
    checkUsable();
    if (inTransaction_) throw DbError("işlem açıkken checkpoint yapılamaz");
    if (wal_.size() == 0) return;
    for (auto& [id, f] : frames_)
        if (f.unsaved) writeBack(id, f);
    data_->sync();  // WAL ancak veri dosyası kalıcı olduktan sonra silinebilir
    wal_.reset();
}

uint32_t Pager::pageCount() { return getU32(read(0)->bytes + kPageCountAt); }
PageId Pager::catalogRoot() { return getU32(read(0)->bytes + kCatalogAt); }
void Pager::setCatalogRoot(PageId root) { putU32(write(0)->bytes + kCatalogAt, root); }

std::vector<PageId> Pager::freePages() {
    std::vector<PageId> result;
    const uint32_t limit = pageCount();
    PageId id = getU32(read(0)->bytes + kFreeHeadAt);
    while (id != 0) {
        const auto page = read(id);
        if (page->bytes[0] != kFreePage || result.size() >= limit)
            throw DbError("veritabanı bozuk: serbest liste");
        result.push_back(id);
        id = getU32(page->bytes + 4);
    }
    return result;
}
