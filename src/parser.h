#pragma once
#include <string_view>

#include "ast.h"

// Parses a single SQL statement. The trailing ';' is optional. Throws DbError on failure.
Statement parse(std::string_view sql);
