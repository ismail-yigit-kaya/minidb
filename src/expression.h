#pragma once
#include <string>
#include <vector>

#include "ast.h"

// SQL üç değerli mantık kullanır: NULL ile karşılaştırmanın sonucu "bilinmiyor"dur.
enum class Truth { False, True, Unknown };

// Koşulun üzerinde çalıştığı satırın bir sütunu. JOIN'de iki tablonun sütunları art arda dizilir.
struct BoundColumn {
    std::string table;
    std::string name;
    ColumnType type;
};

size_t resolveColumn(const ColumnName& name, const std::vector<BoundColumn>& columns);

// Sütun adlarını satırdaki yerlerine bağlar ve türleri denetler. Hatada DbError fırlatır.
void resolveExpr(Expr& e, const std::vector<BoundColumn>& columns);

// Sabitin veya sütunun değerini verir.
const Value& operandValue(const Expr& e, const Row& row);
Truth evaluate(const Expr& e, const Row& row);
