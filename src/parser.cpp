#include "parser.h"

#include <charconv>
#include <set>

#include "error.h"
#include "lexer.h"

namespace {

constexpr int kMaxDepth = 100;        // limit on nested parentheses
constexpr int kMaxConditions = 1000;  // limit on comparisons in one condition

// Lowercases ASCII letters only and leaves UTF-8 letters alone.
std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
    return s;
}

const std::set<std::string> kReserved = {
    "select", "from",  "where",  "and",   "or",     "is",     "not",    "null",   "order",  "by",
    "limit",  "join",  "inner",  "on",    "insert", "into",   "values", "update", "set",    "delete",
    "create", "table", "index",  "drop",  "primary", "asc",   "desc",   "begin",  "commit", "rollback",
    "explain"};

// Recursive descent: one function per grammar rule.
class Parser {
public:
    explicit Parser(std::string_view sql) : tokens_(tokenize(sql)) {}

    Statement parseStatement() {
        Statement result = statement();
        acceptSymbol(";");
        if (peek().kind != TokenKind::End) fail("end of statement");
        return result;
    }

private:
    std::vector<Token> tokens_;
    size_t pos_ = 0;
    int depth_ = 0;
    int conditions_ = 0;

    const Token& peek() const { return tokens_[pos_]; }

    [[noreturn]] void fail(const std::string& expected) const {
        const Token& t = peek();
        const std::string found = t.kind == TokenKind::End ? "the statement ended" : "'" + t.text + "' was found";
        throw DbError("syntax error (position " + std::to_string(t.position) + "): " + expected +
                      " expected, but " + found);
    }

    bool acceptWord(const char* word) {
        if (peek().kind != TokenKind::Identifier || lower(peek().text) != word) return false;
        pos_++;
        return true;
    }
    void expectWord(const char* word) {
        if (!acceptWord(word)) fail(word);
    }
    bool acceptSymbol(const char* symbol) {
        if (peek().kind != TokenKind::Symbol || peek().text != symbol) return false;
        pos_++;
        return true;
    }
    void expectSymbol(const char* symbol) {
        if (!acceptSymbol(symbol)) fail(std::string("'") + symbol + "'");
    }
    std::string name() {
        if (peek().kind != TokenKind::Identifier) fail("name");
        std::string text = lower(peek().text);
        if (kReserved.count(text)) fail("name");
        pos_++;
        return text;
    }
    ColumnName columnName() {
        ColumnName c;
        c.name = name();
        if (acceptSymbol(".")) {
            c.table = c.name;
            c.name = name();
        }
        return c;
    }

    int64_t integer(bool negative) {
        if (peek().kind != TokenKind::Number) fail("number");
        const std::string text = (negative ? "-" : "") + peek().text;
        int64_t value = 0;
        const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
        if (result.ec != std::errc{}) throw DbError("number exceeds the 64-bit range: " + text);
        pos_++;
        return value;
    }
    Value literal() {
        if (peek().kind == TokenKind::String) return tokens_[pos_++].text;
        if (acceptWord("null")) return Value{};
        if (acceptSymbol("-")) return integer(true);
        if (peek().kind == TokenKind::Number) return integer(false);
        fail("value");
    }

    Statement statement() {
        if (acceptWord("create")) {
            if (acceptWord("index")) return createIndex();
            expectWord("table");
            return createTable();
        }
        if (acceptWord("drop")) {
            expectWord("table");
            return DropTableStmt{name()};
        }
        if (acceptWord("insert")) return insert();
        if (acceptWord("select")) return select();
        if (acceptWord("explain")) {
            expectWord("select");
            return ExplainStmt{select()};
        }
        if (acceptWord("update")) return update();
        if (acceptWord("delete")) {
            expectWord("from");
            DeleteStmt s;
            s.table = name();
            s.where = optionalWhere();
            return s;
        }
        if (acceptWord("begin")) return BeginStmt{};
        if (acceptWord("commit")) return CommitStmt{};
        if (acceptWord("rollback")) return RollbackStmt{};
        fail("SQL statement");
    }

    Statement createTable() {
        CreateTableStmt s;
        s.table = name();
        expectSymbol("(");
        bool hasPrimaryKey = false;
        do {
            ColumnDef column;
            column.name = name();
            for (const ColumnDef& other : s.columns)
                if (other.name == column.name) throw DbError("column defined twice: " + column.name);
            if (acceptWord("integer")) column.type = ColumnType::Integer;
            else if (acceptWord("text")) column.type = ColumnType::Text;
            else fail("INTEGER or TEXT");
            if (acceptWord("primary")) {
                expectWord("key");
                if (column.type != ColumnType::Integer)
                    throw DbError("PRIMARY KEY is allowed only on an INTEGER column");
                if (hasPrimaryKey) throw DbError("a table cannot have more than one PRIMARY KEY");
                column.primaryKey = hasPrimaryKey = true;
            }
            s.columns.push_back(column);
        } while (acceptSymbol(","));
        expectSymbol(")");
        return s;
    }

    Statement createIndex() {
        CreateIndexStmt s;
        s.index = name();
        expectWord("on");
        s.table = name();
        expectSymbol("(");
        s.column = name();
        expectSymbol(")");
        return s;
    }

    Statement insert() {
        InsertStmt s;
        expectWord("into");
        s.table = name();
        expectWord("values");
        do {
            expectSymbol("(");
            Row row;
            do row.push_back(literal());
            while (acceptSymbol(","));
            expectSymbol(")");
            s.rows.push_back(std::move(row));
        } while (acceptSymbol(","));
        return s;
    }

    SelectStmt select() {
        SelectStmt s;
        if (!acceptSymbol("*")) {
            const bool isCount = lower(peek().text) == "count" && tokens_[pos_ + 1].text == "(" &&
                                 tokens_[pos_ + 1].kind == TokenKind::Symbol;
            if (isCount) {
                pos_ += 2;
                expectSymbol("*");
                expectSymbol(")");
                s.countStar = true;
            } else {
                do s.columns.push_back(columnName());
                while (acceptSymbol(","));
            }
        }
        expectWord("from");
        s.table = name();
        const bool inner = acceptWord("inner");
        if (acceptWord("join")) {
            JoinClause join;
            join.table = name();
            expectWord("on");
            join.on = orExpr();
            s.join = std::move(join);
        } else if (inner) {
            fail("join");
        }
        s.where = optionalWhere();
        if (acceptWord("order")) {
            expectWord("by");
            OrderBy order;
            order.column = columnName();
            if (acceptWord("desc")) order.descending = true;
            else acceptWord("asc");
            s.orderBy = order;
        }
        if (acceptWord("limit")) s.limit = integer(false);
        return s;
    }

    Statement update() {
        UpdateStmt s;
        s.table = name();
        expectWord("set");
        do {
            Assignment a;
            a.column = name();
            expectSymbol("=");
            a.value = literal();
            s.assignments.push_back(std::move(a));
        } while (acceptSymbol(","));
        s.where = optionalWhere();
        return s;
    }

    ExprPtr optionalWhere() { return acceptWord("where") ? orExpr() : nullptr; }

    static ExprPtr combine(ExprKind kind, ExprPtr left, ExprPtr right) {
        auto e = std::make_unique<Expr>();
        e->kind = kind;
        e->left = std::move(left);
        e->right = std::move(right);
        return e;
    }

    // AND binds tighter than OR, so orExpr combines andExprs.
    ExprPtr orExpr() {
        ExprPtr left = andExpr();
        while (acceptWord("or")) left = combine(ExprKind::Or, std::move(left), andExpr());
        return left;
    }
    ExprPtr andExpr() {
        ExprPtr left = condition();
        while (acceptWord("and")) left = combine(ExprKind::And, std::move(left), condition());
        return left;
    }
    ExprPtr condition() {
        if (acceptSymbol("(")) {
            if (++depth_ > kMaxDepth) throw DbError("too many nested parentheses in condition");
            ExprPtr e = orExpr();
            expectSymbol(")");
            depth_--;
            return e;
        }
        if (++conditions_ > kMaxConditions) throw DbError("too many comparisons in condition");
        ExprPtr left = operand();
        if (acceptWord("is")) {
            const bool negated = acceptWord("not");
            expectWord("null");
            return combine(negated ? ExprKind::IsNotNull : ExprKind::IsNull, std::move(left), nullptr);
        }
        CompareOp op;
        if (acceptSymbol("=")) op = CompareOp::Eq;
        else if (acceptSymbol("!=") || acceptSymbol("<>")) op = CompareOp::Ne;
        else if (acceptSymbol("<=")) op = CompareOp::Le;
        else if (acceptSymbol("<")) op = CompareOp::Lt;
        else if (acceptSymbol(">=")) op = CompareOp::Ge;
        else if (acceptSymbol(">")) op = CompareOp::Gt;
        else fail("comparison operator");
        ExprPtr e = combine(ExprKind::Compare, std::move(left), operand());
        e->op = op;
        return e;
    }
    ExprPtr operand() {
        auto e = std::make_unique<Expr>();
        if (peek().kind == TokenKind::Identifier && lower(peek().text) != "null") {
            e->kind = ExprKind::Column;
            e->column = columnName();
        } else {
            e->kind = ExprKind::Literal;
            e->literal = literal();
        }
        return e;
    }
};

}  // namespace

Statement parse(std::string_view sql) { return Parser(sql).parseStatement(); }
