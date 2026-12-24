#pragma once
#include <string_view>

#include "ast.h"

// Tek bir SQL komutunu çözer. Sondaki ';' isteğe bağlıdır. Hatada DbError fırlatır.
Statement parse(std::string_view sql);
