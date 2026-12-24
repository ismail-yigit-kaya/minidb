#include "file.h"

#include <algorithm>
#include <cstring>

#include "error.h"

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#else
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>

#include <cerrno>
#endif

void MemoryFile::read(uint64_t offset, void* data, size_t length) {
    if (offset + length > data_.size()) throw DbError("dosya beklenenden kısa");
    std::memcpy(data, data_.data() + offset, length);
}

void MemoryFile::write(uint64_t offset, const void* data, size_t length) {
    if (offset + length > data_.size()) data_.resize(static_cast<size_t>(offset + length));
    std::memcpy(data_.data() + offset, data, length);
}

#ifdef _WIN32
namespace {
[[noreturn]] void failWindows(const char* action) {
    throw DbError(std::string(action) + " (Windows hata kodu " + std::to_string(GetLastError()) + ")");
}

class WindowsFile : public File {
public:
    explicit WindowsFile(const std::filesystem::path& path) {
        // Paylaşım modu 0: başka hiçbir süreç dosyayı aynı anda açamaz.
        handle_ = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) {
            if (GetLastError() == ERROR_SHARING_VIOLATION)
                throw DbError("veritabanını başka bir program kullanıyor");
            failWindows("dosya açılamadı");
        }
    }
    ~WindowsFile() override { CloseHandle(handle_); }

    uint64_t size() override {
        LARGE_INTEGER s;
        if (!GetFileSizeEx(handle_, &s)) failWindows("dosya boyutu okunamadı");
        return static_cast<uint64_t>(s.QuadPart);
    }
    void read(uint64_t offset, void* data, size_t length) override {
        auto* p = static_cast<uint8_t*>(data);
        while (length > 0) {
            OVERLAPPED at = position(offset);
            DWORD done = 0;
            const DWORD part = static_cast<DWORD>(std::min<size_t>(length, 1u << 30));
            if (!ReadFile(handle_, p, part, &done, &at) && GetLastError() != ERROR_HANDLE_EOF)
                failWindows("okuma hatası");
            if (done == 0) throw DbError("dosya beklenenden kısa");
            p += done, offset += done, length -= done;
        }
    }
    void write(uint64_t offset, const void* data, size_t length) override {
        auto* p = static_cast<const uint8_t*>(data);
        while (length > 0) {
            OVERLAPPED at = position(offset);
            DWORD done = 0;
            const DWORD part = static_cast<DWORD>(std::min<size_t>(length, 1u << 30));
            if (!WriteFile(handle_, p, part, &done, &at) || done == 0) failWindows("yazma hatası");
            p += done, offset += done, length -= done;
        }
    }
    void truncate(uint64_t length) override {
        FILE_END_OF_FILE_INFO info;
        info.EndOfFile.QuadPart = static_cast<LONGLONG>(length);
        if (!SetFileInformationByHandle(handle_, FileEndOfFileInfo, &info, sizeof info))
            failWindows("dosya kısaltılamadı");
    }
    void sync() override {
        if (!FlushFileBuffers(handle_)) failWindows("veri diske zorlanamadı");
    }

private:
    HANDLE handle_;
    static OVERLAPPED position(uint64_t offset) {
        OVERLAPPED o{};
        o.Offset = static_cast<DWORD>(offset);
        o.OffsetHigh = static_cast<DWORD>(offset >> 32);
        return o;
    }
};
}  // namespace

std::unique_ptr<File> openFile(const std::filesystem::path& path) {
    return std::make_unique<WindowsFile>(path);
}
#else
namespace {
[[noreturn]] void failPosix(const char* action) {
    throw DbError(std::string(action) + ": " + std::strerror(errno));
}

class PosixFile : public File {
public:
    explicit PosixFile(const std::filesystem::path& path) {
        fd_ = ::open(path.c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0644);
        if (fd_ < 0) failPosix("dosya açılamadı");
        if (::flock(fd_, LOCK_EX | LOCK_NB) != 0) {
            ::close(fd_);
            throw DbError("veritabanını başka bir program kullanıyor");
        }
        // Yeni dosyanın adı da kalıcı olsun diye klasörü diske zorlarız.
        const auto parent = path.has_parent_path() ? path.parent_path() : std::filesystem::path(".");
        const int dir = ::open(parent.c_str(), O_RDONLY | O_CLOEXEC);
        if (dir >= 0) {
            ::fsync(dir);
            ::close(dir);
        }
    }
    ~PosixFile() override { ::close(fd_); }

    uint64_t size() override {
        struct stat s;
        if (::fstat(fd_, &s) != 0) failPosix("dosya boyutu okunamadı");
        return static_cast<uint64_t>(s.st_size);
    }
    void read(uint64_t offset, void* data, size_t length) override {
        auto* p = static_cast<uint8_t*>(data);
        while (length > 0) {
            const ssize_t done = ::pread(fd_, p, length, static_cast<off_t>(offset));
            if (done < 0 && errno == EINTR) continue;
            if (done < 0) failPosix("okuma hatası");
            if (done == 0) throw DbError("dosya beklenenden kısa");
            p += done, offset += static_cast<uint64_t>(done), length -= static_cast<size_t>(done);
        }
    }
    void write(uint64_t offset, const void* data, size_t length) override {
        auto* p = static_cast<const uint8_t*>(data);
        while (length > 0) {
            const ssize_t done = ::pwrite(fd_, p, length, static_cast<off_t>(offset));
            if (done < 0 && errno == EINTR) continue;
            if (done <= 0) failPosix("yazma hatası");
            p += done, offset += static_cast<uint64_t>(done), length -= static_cast<size_t>(done);
        }
    }
    void truncate(uint64_t length) override {
        if (::ftruncate(fd_, static_cast<off_t>(length)) != 0) failPosix("dosya kısaltılamadı");
    }
    void sync() override {
        if (::fsync(fd_) != 0) failPosix("veri diske zorlanamadı");
    }

private:
    int fd_;
};
}  // namespace

std::unique_ptr<File> openFile(const std::filesystem::path& path) {
    return std::make_unique<PosixFile>(path);
}
#endif
