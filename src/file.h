#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

// Diskle konuşan en alt katman. Testler bunun yerine sahte bir dosya koyar.
class File {
public:
    virtual ~File() = default;
    virtual uint64_t size() = 0;
    virtual void read(uint64_t offset, void* data, size_t length) = 0;  // eksik okuma hatadır
    virtual void write(uint64_t offset, const void* data, size_t length) = 0;
    virtual void truncate(uint64_t length) = 0;
    virtual void sync() = 0;  // veriyi işletim sistemi önbelleğinden diske zorlar
};

// Dosyayı açar, yoksa oluşturur. Başka bir süreç kullanıyorsa DbError fırlatır.
std::unique_ptr<File> openFile(const std::filesystem::path& path);

// Yalnızca bellekte duran dosya.
class MemoryFile : public File {
public:
    uint64_t size() override { return data_.size(); }
    void read(uint64_t offset, void* data, size_t length) override;
    void write(uint64_t offset, const void* data, size_t length) override;
    void truncate(uint64_t length) override { data_.resize(static_cast<size_t>(length)); }
    void sync() override {}

private:
    std::vector<uint8_t> data_;
};
