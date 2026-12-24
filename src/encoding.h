#pragma once
#include <string>
#include <string_view>

#include "value.h"

// Satırların ve anahtarların diskteki bayt hali.

// Sıra koruyan kodlama: bayt bayt karşılaştırma, değerlerin sırasıyla aynı sonucu verir.
std::string encodeKey(const Value& v);
std::string encodeRowId(int64_t id);
int64_t decodeRowId(std::string_view bytes);  // son 8 bayta bakar, indeks anahtarında da çalışır

std::string encodeRow(const Row& row);
Row decodeRow(std::string_view bytes);
