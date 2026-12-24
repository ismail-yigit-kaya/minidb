#pragma once
#include <string>
#include <string_view>

#include "value.h"

// On-disk byte form of rows and keys.

// Order-preserving encoding: comparing the bytes gives the same result as comparing the values.
std::string encodeKey(const Value& v);
std::string encodeRowId(int64_t id);
int64_t decodeRowId(std::string_view bytes);  // reads the last 8 bytes, so it also works on index keys

std::string encodeRow(const Row& row);
Row decodeRow(std::string_view bytes);
