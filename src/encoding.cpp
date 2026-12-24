#include "encoding.h"

#include "bytes.h"
#include "error.h"

namespace {
constexpr char kNull = 0, kInteger = 1, kText = 2;
}

std::string encodeRowId(int64_t id) {
    // İşaret bitini çevirip büyük baytı başa koyunca negatifler pozitiflerden önce sıralanır.
    const uint64_t u = static_cast<uint64_t>(id) ^ (1ull << 63);
    std::string s(8, '\0');
    for (int i = 0; i < 8; i++) s[i] = static_cast<char>(u >> (56 - 8 * i));
    return s;
}

int64_t decodeRowId(std::string_view bytes) {
    if (bytes.size() < 8) throw DbError("veritabanı bozuk: geçersiz anahtar");
    uint64_t u = 0;
    for (char c : bytes.substr(bytes.size() - 8)) u = (u << 8) | static_cast<unsigned char>(c);
    return static_cast<int64_t>(u ^ (1ull << 63));
}

std::string encodeKey(const Value& v) {
    if (const auto* number = std::get_if<int64_t>(&v)) return kInteger + encodeRowId(*number);
    if (const auto* text = std::get_if<std::string>(&v)) {
        // Metnin sonu 00 00 ile işaretlenir; metindeki 00 baytı 00 FF olarak yazılır.
        std::string s(1, kText);
        for (char c : *text) {
            s += c;
            if (c == '\0') s += '\xFF';
        }
        s.append(2, '\0');
        return s;
    }
    return std::string(1, kNull);
}

std::string encodeRow(const Row& row) {
    std::string s;
    for (const Value& v : row) {
        if (const auto* number = std::get_if<int64_t>(&v)) {
            uint8_t b[8];
            putU64(b, static_cast<uint64_t>(*number));
            s += kInteger;
            s.append(reinterpret_cast<const char*>(b), 8);
        } else if (const auto* text = std::get_if<std::string>(&v)) {
            uint8_t b[4];
            putU32(b, static_cast<uint32_t>(text->size()));
            s += kText;
            s.append(reinterpret_cast<const char*>(b), 4);
            s += *text;
        } else {
            s += kNull;
        }
    }
    return s;
}

Row decodeRow(std::string_view bytes) {
    Row row;
    size_t at = 0;
    const auto take = [&](size_t n) {
        if (n > bytes.size() - at) throw DbError("veritabanı bozuk: geçersiz satır");
        const std::string_view part = bytes.substr(at, n);
        at += n;
        return part;
    };
    while (at < bytes.size()) {
        const char tag = take(1)[0];
        if (tag == kNull) {
            row.emplace_back();
        } else if (tag == kInteger) {
            row.emplace_back(static_cast<int64_t>(getU64(reinterpret_cast<const uint8_t*>(take(8).data()))));
        } else if (tag == kText) {
            const uint32_t length = getU32(reinterpret_cast<const uint8_t*>(take(4).data()));
            row.emplace_back(std::string(take(length)));
        } else {
            throw DbError("veritabanı bozuk: geçersiz satır");
        }
    }
    return row;
}
