#pragma once
#include <cstdint>
#include <filesystem>
#include <memory>
#include <vector>

// The lowest layer, which talks to the disk. Tests replace it with a fake file.
class File {
public:
    virtual ~File() = default;
    virtual uint64_t size() = 0;
    virtual void read(uint64_t offset, void* data, size_t length) = 0;  // a short read is an error
    virtual void write(uint64_t offset, const void* data, size_t length) = 0;
    virtual void truncate(uint64_t length) = 0;
    virtual void sync() = 0;  // forces data out of the operating system cache onto the disk
};

// Opens the file, creating it if needed. Throws DbError if another process is using it.
std::unique_ptr<File> openFile(const std::filesystem::path& path);

// A file that lives only in memory.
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
