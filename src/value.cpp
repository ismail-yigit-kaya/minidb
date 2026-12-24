#include "value.h"

int compareValues(const Value& a, const Value& b) {
    if (a.index() != b.index()) return a.index() < b.index() ? -1 : 1;
    if (const auto* x = std::get_if<int64_t>(&a)) {
        int64_t y = std::get<int64_t>(b);
        return *x < y ? -1 : (*x > y ? 1 : 0);
    }
    if (const auto* x = std::get_if<std::string>(&a)) {
        int c = x->compare(std::get<std::string>(b));
        return c < 0 ? -1 : (c > 0 ? 1 : 0);
    }
    return 0;  // ikisi de NULL
}

std::string toDisplay(const Value& v) {
    if (const auto* number = std::get_if<int64_t>(&v)) return std::to_string(*number);
    if (const auto* text = std::get_if<std::string>(&v)) return *text;
    return "NULL";
}
