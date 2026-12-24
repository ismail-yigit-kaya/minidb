#include "wal.h"

#include <cstring>

#include "bytes.h"

namespace {
constexpr uint32_t kPageRecord = 0x50474D44;    // "DMGP"
constexpr uint32_t kCommitRecord = 0x434F4D44;  // "DMOC"
constexpr size_t kHeaderSize = 16;

// FNV-1a: a simple checksum. Detects accidental corruption, not deliberate tampering.
uint64_t hashBytes(uint64_t h, const uint8_t* data, size_t length) {
    for (size_t i = 0; i < length; i++) h = (h ^ data[i]) * 1099511628211ull;
    return h;
}
}  // namespace

std::map<PageId, Page> Wal::recover() {
    std::map<PageId, Page> committed;
    std::map<PageId, Page> current;  // transaction whose commit record we have not seen yet
    const uint64_t fileSize = file_->size();
    uint64_t position = 0;
    uint64_t checksum = kSeed;
    while (position + kHeaderSize <= fileSize) {
        uint8_t header[kHeaderSize];
        file_->read(position, header, kHeaderSize);
        position += kHeaderSize;
        const uint32_t type = getU32(header);
        checksum = hashBytes(checksum, header, 8);
        if (type == kPageRecord) {
            if (position + kPageSize > fileSize) break;
            Page page;
            file_->read(position, page.bytes, kPageSize);
            position += kPageSize;
            checksum = hashBytes(checksum, page.bytes, kPageSize);
            if (checksum != getU64(header + 8)) break;
            current[getU32(header + 4)] = page;
        } else if (type == kCommitRecord) {
            if (checksum != getU64(header + 8)) break;
            for (auto& [id, page] : current) committed[id] = page;
            current.clear();
        } else {
            break;
        }
    }
    return committed;
}

void Wal::commit(const std::vector<std::pair<PageId, const Page*>>& pages) {
    std::vector<uint8_t> buffer(pages.size() * (kHeaderSize + kPageSize) + kHeaderSize);
    uint8_t* p = buffer.data();
    uint64_t checksum = checksum_;
    for (const auto& [id, page] : pages) {
        putU32(p, kPageRecord);
        putU32(p + 4, id);
        checksum = hashBytes(hashBytes(checksum, p, 8), page->bytes, kPageSize);
        putU64(p + 8, checksum);
        std::memcpy(p + kHeaderSize, page->bytes, kPageSize);
        p += kHeaderSize + kPageSize;
    }
    putU32(p, kCommitRecord);
    putU32(p + 4, static_cast<uint32_t>(pages.size()));
    checksum = hashBytes(checksum, p, 8);
    putU64(p + 8, checksum);

    file_->write(end_, buffer.data(), buffer.size());
    file_->sync();
    end_ += buffer.size();
    checksum_ = checksum;
}

void Wal::reset() {
    file_->truncate(0);
    file_->sync();
    end_ = 0;
    checksum_ = kSeed;
}
