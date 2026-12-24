#pragma once
#include <string>
#include <vector>

#include "ast.h"

// SQL uses three-valued logic: comparing with NULL yields "unknown".
enum class Truth { False, True, Unknown };

// A column of the row a condition runs on. In a JOIN, the columns of both tables are placed one after another.
struct BoundColumn {
    std::string table;
    std::string name;
    ColumnType type;
};

size_t resolveColumn(const ColumnName& name, const std::vector<BoundColumn>& columns);

// Binds column names to row positions and checks types. Throws DbError on failure.
void resolveExpr(Expr& e, const std::vector<BoundColumn>& columns);

// Returns the value of a literal or a column.
const Value& operandValue(const Expr& e, const Row& row);
Truth evaluate(const Expr& e, const Row& row);
