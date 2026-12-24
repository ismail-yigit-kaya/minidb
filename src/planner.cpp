#include "planner.h"

void splitAnd(const Expr* e, std::vector<const Expr*>& out) {
    if (!e) return;
    if (e->kind == ExprKind::And) {
        splitAnd(e->left.get(), out);
        splitAnd(e->right.get(), out);
    } else {
        out.push_back(e);
    }
}

namespace {
// Flips the operator so that 5 < a can be treated as a > 5.
CompareOp flip(CompareOp op) {
    switch (op) {
        case CompareOp::Lt: return CompareOp::Gt;
        case CompareOp::Le: return CompareOp::Ge;
        case CompareOp::Gt: return CompareOp::Lt;
        case CompareOp::Ge: return CompareOp::Le;
        default: return op;
    }
}

std::string describe(const Expr& e, const std::vector<BoundColumn>& columns) {
    if (e.kind == ExprKind::Column) return columns[e.columnIndex].table + "." + columns[e.columnIndex].name;
    if (std::holds_alternative<std::string>(e.literal)) return "'" + toDisplay(e.literal) + "'";
    return toDisplay(e.literal);
}

// The equality and bounds that the conditions imply for a single column.
struct Bounds {
    const Expr *equal = nullptr, *low = nullptr, *high = nullptr;
    std::string text;
    int score() const { return equal ? 2 : (low || high ? 1 : 0); }
};

Bounds boundsFor(size_t column, size_t firstColumn, const std::vector<const Expr*>& conditions,
                 const std::vector<BoundColumn>& columns) {
    Bounds b;
    const std::string name = columns[column].name;
    std::string rangeText;
    for (const Expr* c : conditions) {
        if (c->kind != ExprKind::Compare) continue;
        for (const bool swapped : {false, true}) {
            const Expr& self = swapped ? *c->right : *c->left;
            const Expr& other = swapped ? *c->left : *c->right;
            if (self.kind != ExprKind::Column || self.columnIndex != column) continue;
            if (other.kind == ExprKind::Column && other.columnIndex >= firstColumn) continue;
            const CompareOp op = swapped ? flip(c->op) : c->op;
            const auto addRange = [&](const Expr*& slot, const char* sign) {
                if (slot) return;  // second bound in the same direction: the first is enough, the condition filters the rest
                slot = &other;
                rangeText += (rangeText.empty() ? "" : " AND ") + name + sign + describe(other, columns);
            };
            switch (op) {
                case CompareOp::Eq:
                    if (!b.equal) {
                        b.equal = &other;
                        b.text = name + " = " + describe(other, columns);
                    }
                    break;
                case CompareOp::Gt: addRange(b.low, " > "); break;
                case CompareOp::Ge: addRange(b.low, " >= "); break;
                case CompareOp::Lt: addRange(b.high, " < "); break;
                case CompareOp::Le: addRange(b.high, " <= "); break;
                case CompareOp::Ne: break;
            }
        }
    }
    if (!b.equal) b.text = rangeText;
    return b;
}
}  // namespace

AccessPath choosePath(const Table& table, size_t firstColumn, const std::vector<const Expr*>& conditions,
                      const std::vector<BoundColumn>& columns) {
    AccessPath best;
    best.description = "FULL SCAN " + table.name;
    int bestScore = 0;
    // Equality beats a range and a primary key beats an index, which needs an extra lookup for each row.
    const auto consider = [&](const Bounds& b, const Index* index) {
        if (b.score() <= bestScore) return;
        bestScore = b.score();
        best.kind = index ? AccessPath::Kind::Index : AccessPath::Kind::PrimaryKey;
        best.index = index;
        best.equal = b.equal;
        best.low = b.equal ? nullptr : b.low;
        best.high = b.equal ? nullptr : b.high;
        best.description = std::string(index ? "INDEX " : "PRIMARY KEY ") + (b.equal ? "SEARCH " : "RANGE ") +
                           (index ? index->name + " ON " : "") + table.name + " (" + b.text + ")";
    };
    if (table.primaryKey)
        consider(boundsFor(firstColumn + *table.primaryKey, firstColumn, conditions, columns), nullptr);
    for (const Index& index : table.indexes)
        consider(boundsFor(firstColumn + index.column, firstColumn, conditions, columns), &index);
    return best;
}
