#pragma once
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "value.h"

// Parser'ın ürettiği, Database'in çalıştırdığı komut yapıları.

enum class ColumnType { Integer, Text };

struct ColumnDef {
    std::string name;
    ColumnType type;
    bool primaryKey = false;
};

// "tablo.sutun" veya yalnızca "sutun" (o zaman table boştur).
struct ColumnName {
    std::string table;
    std::string name;
};

enum class ExprKind { Literal, Column, Compare, And, Or, IsNull, IsNotNull };
enum class CompareOp { Eq, Ne, Lt, Le, Gt, Ge };

// WHERE koşulu bir ağaçtır: a = 1 AND b > 2 -> And(Compare, Compare)
struct Expr {
    ExprKind kind;
    Value literal;                      // Literal
    ColumnName column;                  // Column
    size_t columnIndex = 0;             // Column: satırdaki yeri, resolveExpr doldurur
    CompareOp op = CompareOp::Eq;       // Compare
    std::unique_ptr<Expr> left, right;  // IsNull ve IsNotNull yalnızca left kullanır
};
using ExprPtr = std::unique_ptr<Expr>;

struct CreateTableStmt { std::string table; std::vector<ColumnDef> columns; };
struct CreateIndexStmt { std::string index, table, column; };
struct DropTableStmt { std::string table; };
struct InsertStmt { std::string table; std::vector<Row> rows; };

struct OrderBy { ColumnName column; bool descending = false; };
struct JoinClause { std::string table; ExprPtr on; };
struct SelectStmt {
    std::string table;
    std::optional<JoinClause> join;
    std::vector<ColumnName> columns;  // boşsa bütün sütunlar (*)
    bool countStar = false;
    ExprPtr where;
    std::optional<OrderBy> orderBy;
    std::optional<int64_t> limit;
};
struct ExplainStmt { SelectStmt select; };

struct Assignment { std::string column; Value value; };
struct UpdateStmt { std::string table; std::vector<Assignment> assignments; ExprPtr where; };
struct DeleteStmt { std::string table; ExprPtr where; };

struct BeginStmt {};
struct CommitStmt {};
struct RollbackStmt {};

using Statement = std::variant<CreateTableStmt, CreateIndexStmt, DropTableStmt, InsertStmt, SelectStmt,
                               ExplainStmt, UpdateStmt, DeleteStmt, BeginStmt, CommitStmt, RollbackStmt>;
