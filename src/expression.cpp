#include "expression.h"

#include <optional>

#include "error.h"

size_t resolveColumn(const ColumnName& name, const std::vector<BoundColumn>& columns) {
    std::optional<size_t> found;
    for (size_t i = 0; i < columns.size(); i++) {
        if (columns[i].name != name.name) continue;
        if (!name.table.empty() && columns[i].table != name.table) continue;
        if (found) throw DbError("ambiguous column name, use table.column: " + name.name);
        found = i;
    }
    if (!found)
        throw DbError("column not found: " + (name.table.empty() ? "" : name.table + ".") + name.name);
    return *found;
}

// A literal NULL has no type and can be compared with any column.
static std::optional<ColumnType> typeOf(const Expr& e, const std::vector<BoundColumn>& columns) {
    if (e.kind == ExprKind::Column) return columns[e.columnIndex].type;
    if (std::holds_alternative<int64_t>(e.literal)) return ColumnType::Integer;
    if (std::holds_alternative<std::string>(e.literal)) return ColumnType::Text;
    return std::nullopt;
}

void resolveExpr(Expr& e, const std::vector<BoundColumn>& columns) {
    if (e.kind == ExprKind::Column) e.columnIndex = resolveColumn(e.column, columns);
    if (e.left) resolveExpr(*e.left, columns);
    if (e.right) resolveExpr(*e.right, columns);
    if (e.kind == ExprKind::Compare) {
        const auto left = typeOf(*e.left, columns);
        const auto right = typeOf(*e.right, columns);
        if (left && right && *left != *right) throw DbError("cannot compare INTEGER with TEXT");
    }
}

const Value& operandValue(const Expr& e, const Row& row) {
    return e.kind == ExprKind::Column ? row[e.columnIndex] : e.literal;
}

Truth evaluate(const Expr& e, const Row& row) {
    const auto truth = [](bool b) { return b ? Truth::True : Truth::False; };
    switch (e.kind) {
        case ExprKind::And: {
            const Truth a = evaluate(*e.left, row);
            if (a == Truth::False) return a;
            const Truth b = evaluate(*e.right, row);
            if (b == Truth::False) return b;
            return a == Truth::True && b == Truth::True ? Truth::True : Truth::Unknown;
        }
        case ExprKind::Or: {
            const Truth a = evaluate(*e.left, row);
            if (a == Truth::True) return a;
            const Truth b = evaluate(*e.right, row);
            if (b == Truth::True) return b;
            return a == Truth::False && b == Truth::False ? Truth::False : Truth::Unknown;
        }
        case ExprKind::IsNull: return truth(isNull(operandValue(*e.left, row)));
        case ExprKind::IsNotNull: return truth(!isNull(operandValue(*e.left, row)));
        case ExprKind::Compare: {
            const Value& a = operandValue(*e.left, row);
            const Value& b = operandValue(*e.right, row);
            if (isNull(a) || isNull(b)) return Truth::Unknown;
            const int c = compareValues(a, b);
            switch (e.op) {
                case CompareOp::Eq: return truth(c == 0);
                case CompareOp::Ne: return truth(c != 0);
                case CompareOp::Lt: return truth(c < 0);
                case CompareOp::Le: return truth(c <= 0);
                case CompareOp::Gt: return truth(c > 0);
                case CompareOp::Ge: return truth(c >= 0);
            }
            break;
        }
        default: break;
    }
    throw DbError("invalid condition");
}
