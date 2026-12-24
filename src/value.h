#pragma once
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

// The value of one cell. std::monostate means SQL NULL.
using Value = std::variant<std::monostate, int64_t, std::string>;
using Row = std::vector<Value>;

inline bool isNull(const Value& v) { return std::holds_alternative<std::monostate>(v); }

// Order: NULL < INTEGER < TEXT. The result is -1, 0 or 1.
int compareValues(const Value& a, const Value& b);
std::string toDisplay(const Value& v);
