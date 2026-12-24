#pragma once
#include <string>
#include <vector>

#include "ast.h"
#include "expression.h"

struct Index {
    std::string name;
    uint32_t root;
    size_t column;
};
struct Table {
    std::string name;
    uint32_t root;
    std::vector<ColumnDef> columns;
    std::optional<size_t> primaryKey;
    std::vector<Index> indexes;
};

// Bir tablonun satırlarına nasıl ulaşılacağı.
struct AccessPath {
    enum class Kind { FullScan, PrimaryKey, Index } kind = Kind::FullScan;
    const Index* index = nullptr;
    // equal doluysa nokta araması, değilse low/high ile aralık taraması yapılır.
    const Expr* equal = nullptr;
    const Expr* low = nullptr;
    const Expr* high = nullptr;
    std::string description;  // EXPLAIN çıktısı
};

// Koşullara bakıp en ucuz yolu seçer. Sütunları satırda firstColumn'dan başlayan tablo içindir;
// daha küçük numaralı sütunlar (JOIN'in sol tablosu) o anda bilinen değerler sayılır.
//
// Yol yalnızca aranacak satırları azaltır. Koşulun tamamı her satırda ayrıca hesaplanır.
AccessPath choosePath(const Table& table, size_t firstColumn, const std::vector<const Expr*>& conditions,
                      const std::vector<BoundColumn>& columns);

// a AND b AND c -> [a, b, c]
void splitAnd(const Expr* e, std::vector<const Expr*>& out);
