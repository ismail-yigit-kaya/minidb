#pragma once
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

// Bir hücredeki değer. std::monostate, SQL'deki NULL demektir.
using Value = std::variant<std::monostate, int64_t, std::string>;
using Row = std::vector<Value>;

inline bool isNull(const Value& v) { return std::holds_alternative<std::monostate>(v); }

// Sıralama: NULL < INTEGER < TEXT. Sonuç -1, 0 veya 1'dir.
int compareValues(const Value& a, const Value& b);
std::string toDisplay(const Value& v);
