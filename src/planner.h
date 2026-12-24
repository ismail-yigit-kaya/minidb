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

// How to reach the rows of a table.
struct AccessPath {
    enum class Kind { FullScan, PrimaryKey, Index } kind = Kind::FullScan;
    const Index* index = nullptr;
    // If equal is set this is a point lookup; otherwise a range scan using low/high.
    const Expr* equal = nullptr;
    const Expr* low = nullptr;
    const Expr* high = nullptr;
    std::string description;  // EXPLAIN output
};

// Picks the cheapest path from the conditions, for a table whose columns start at firstColumn in the row;
// lower-numbered columns (the left table of a JOIN) are treated as already known values.
//
// The path only narrows down the candidate rows. The full condition is still evaluated for each row.
AccessPath choosePath(const Table& table, size_t firstColumn, const std::vector<const Expr*>& conditions,
                      const std::vector<BoundColumn>& columns);

// a AND b AND c -> [a, b, c]
void splitAnd(const Expr* e, std::vector<const Expr*>& out);
