#include "database.h"

#include <algorithm>
#include <set>

#include "encoding.h"
#include "error.h"
#include "expression.h"
#include "parser.h"

namespace {
std::filesystem::path walPath(std::filesystem::path path) { return path += ".wal"; }

std::vector<BoundColumn> bind(const Table& t) {
    std::vector<BoundColumn> result;
    for (const ColumnDef& c : t.columns) result.push_back({t.name, c.name, c.type});
    return result;
}

void checkValue(const ColumnDef& column, const Value& v) {
    if (isNull(v)) {
        if (column.primaryKey) throw DbError("PRIMARY KEY cannot be NULL: " + column.name);
        return;
    }
    const ColumnType actual = std::holds_alternative<int64_t>(v) ? ColumnType::Integer : ColumnType::Text;
    if (actual != column.type)
        throw DbError("column " + column.name + " expects " +
                      (column.type == ColumnType::Integer ? "INTEGER" : "TEXT") + " values");
}

std::string indexKey(const Value& v, int64_t rowId) { return encodeKey(v) + encodeRowId(rowId); }
}  // namespace

Database::Database(const std::filesystem::path& path, PagerOptions options) {
    // Open the data file first: its lock also protects the WAL.
    auto data = openFile(path);
    auto wal = openFile(walPath(path));
    pager_ = std::make_unique<Pager>(std::move(data), std::move(wal), options);
    initialize();
}

Database::Database(std::unique_ptr<File> data, std::unique_ptr<File> wal, PagerOptions options)
    : pager_(std::make_unique<Pager>(std::move(data), std::move(wal), options)) {
    initialize();
}

std::unique_ptr<Database> Database::inMemory() {
    return std::make_unique<Database>(std::make_unique<MemoryFile>(), std::make_unique<MemoryFile>());
}

void Database::initialize() {
    if (pager_->catalogRoot() == 0) {
        pager_->begin();
        pager_->setCatalogRoot(BTree::create(*pager_));
        pager_->commit();
    }
    loadCatalog();
}

// The catalog is a B+ tree too: the key is the name, the value is the table or index definition.
//   table: ["table", root, (column name, type, is primary key)...]
//   index: ["index", root, table name, column number]
void Database::loadCatalog() {
    tables_.clear();
    std::vector<std::pair<std::string, Row>> indexes;
    for (auto cursor = catalog().first(); cursor.valid(); cursor.next()) {
        const std::string name(cursor.key());
        Row row = decodeRow(cursor.value());
        if (std::get<std::string>(row.at(0)) == "index") {
            indexes.push_back({name, std::move(row)});
            continue;
        }
        Table t;
        t.name = name;
        t.root = static_cast<PageId>(std::get<int64_t>(row.at(1)));
        for (size_t i = 2; i < row.size(); i += 3) {
            ColumnDef c;
            c.name = std::get<std::string>(row.at(i));
            c.type = static_cast<ColumnType>(std::get<int64_t>(row.at(i + 1)));
            c.primaryKey = std::get<int64_t>(row.at(i + 2)) != 0;
            if (c.primaryKey) t.primaryKey = t.columns.size();
            t.columns.push_back(c);
        }
        tables_[name] = std::move(t);
    }
    for (const auto& [name, row] : indexes)
        table(std::get<std::string>(row.at(2)))
            .indexes.push_back({name, static_cast<PageId>(std::get<int64_t>(row.at(1))),
                                static_cast<size_t>(std::get<int64_t>(row.at(3)))});
}

Table& Database::table(const std::string& name) {
    const auto it = tables_.find(name);
    if (it == tables_.end()) throw DbError("table not found: " + name);
    return it->second;
}

void Database::requireFreeName(const std::string& name) {
    if (catalog().get(name)) throw DbError("name already in use: " + name);
}

Result Database::execute(std::string_view sql) {
    const bool wasOpen = pager_->inTransaction();
    try {
        Statement statement = parse(sql);
        if (std::holds_alternative<BeginStmt>(statement)) {
            pager_->begin();
            return {};
        }
        if (std::holds_alternative<CommitStmt>(statement)) {
            pager_->commit();
            return {};
        }
        if (std::holds_alternative<RollbackStmt>(statement)) {
            if (!wasOpen) throw DbError("no open transaction");
            pager_->rollback();
            loadCatalog();
            return {};
        }
        // Without BEGIN, every statement is its own transaction.
        if (!wasOpen) pager_->begin();
        Result result = run(statement);
        if (!wasOpen) pager_->commit();
        return result;
    } catch (const std::exception& error) {
        if (pager_->inTransaction()) {
            pager_->rollback();
            if (!pager_->failed()) loadCatalog();
        }
        const std::string message = error.what();
        throw DbError(wasOpen && !pager_->failed() ? message + " (the open transaction was rolled back)" : message);
    }
}

Result Database::run(Statement& statement) {
    if (auto* s = std::get_if<CreateTableStmt>(&statement)) return createTable(*s);
    if (auto* s = std::get_if<CreateIndexStmt>(&statement)) return createIndex(*s);
    if (auto* s = std::get_if<DropTableStmt>(&statement)) return dropTable(*s);
    if (auto* s = std::get_if<InsertStmt>(&statement)) return insert(*s);
    if (auto* s = std::get_if<SelectStmt>(&statement)) return select(*s, false);
    if (auto* s = std::get_if<ExplainStmt>(&statement)) return select(s->select, true);
    if (auto* s = std::get_if<UpdateStmt>(&statement)) return update(*s);
    if (auto* s = std::get_if<DeleteStmt>(&statement)) return remove(*s);
    throw DbError("unsupported statement");
}

Result Database::createTable(const CreateTableStmt& s) {
    requireFreeName(s.table);
    Table t;
    t.name = s.table;
    t.root = BTree::create(*pager_);
    t.columns = s.columns;
    Row definition = {std::string("table"), int64_t{t.root}};
    for (size_t i = 0; i < s.columns.size(); i++) {
        const ColumnDef& c = s.columns[i];
        if (c.primaryKey) t.primaryKey = i;
        definition.push_back(c.name);
        definition.emplace_back(static_cast<int64_t>(c.type));
        definition.emplace_back(int64_t{c.primaryKey});
    }
    catalog().put(s.table, encodeRow(definition));
    tables_[s.table] = std::move(t);
    return {};
}

Result Database::createIndex(const CreateIndexStmt& s) {
    Table& t = table(s.table);
    requireFreeName(s.index);
    const size_t column = resolveColumn({"", s.column}, bind(t));
    const Index index{s.index, BTree::create(*pager_), column};
    BTree tree(*pager_, index.root);
    scan(t, AccessPath{}, {}, [&](int64_t rowId, Row& row) {
        tree.put(indexKey(row[column], rowId), "");
        return true;
    });
    catalog().put(s.index, encodeRow({std::string("index"), int64_t{index.root}, s.table,
                                      static_cast<int64_t>(column)}));
    t.indexes.push_back(index);
    return {};
}

Result Database::dropTable(const DropTableStmt& s) {
    const Table& t = table(s.table);
    for (const Index& index : t.indexes) {
        BTree(*pager_, index.root).destroy();
        catalog().remove(index.name);
    }
    BTree(*pager_, t.root).destroy();
    catalog().remove(s.table);
    tables_.erase(s.table);
    return {};
}

void Database::addRow(const Table& t, int64_t rowId, const Row& row) {
    BTree tree(*pager_, t.root);
    const std::string key = encodeRowId(rowId);
    if (tree.get(key)) throw DbError("PRIMARY KEY already exists: " + std::to_string(rowId));
    tree.put(key, encodeRow(row));
    for (const Index& index : t.indexes)
        BTree(*pager_, index.root).put(indexKey(row[index.column], rowId), "");
}

void Database::removeRow(const Table& t, int64_t rowId, const Row& row) {
    BTree(*pager_, t.root).remove(encodeRowId(rowId));
    for (const Index& index : t.indexes)
        BTree(*pager_, index.root).remove(indexKey(row[index.column], rowId));
}

Result Database::insert(InsertStmt& s) {
    const Table& t = table(s.table);
    // Without a PRIMARY KEY we assign the row number: largest number + 1.
    int64_t last = 0;
    if (!t.primaryKey)
        if (const auto key = BTree(*pager_, t.root).lastKey()) last = decodeRowId(*key);
    for (const Row& row : s.rows) {
        if (row.size() != t.columns.size())
            throw DbError("table " + t.name + " has " + std::to_string(t.columns.size()) + " columns, but " +
                          std::to_string(row.size()) + " values were given");
        for (size_t i = 0; i < row.size(); i++) checkValue(t.columns[i], row[i]);
        addRow(t, t.primaryKey ? std::get<int64_t>(row[*t.primaryKey]) : ++last, row);
    }
    Result result;
    result.affected = static_cast<int64_t>(s.rows.size());
    return result;
}

void Database::scan(const Table& t, const AccessPath& path, const Row& outer, const RowVisitor& visit) {
    BTree tree(*pager_, t.root);
    if (path.kind == AccessPath::Kind::FullScan) {
        for (auto c = tree.first(); c.valid(); c.next()) {
            Row row = decodeRow(c.value());
            if (!visit(decodeRowId(c.key()), row)) return;
        }
        return;
    }

    // Convert the bounds to bytes. Comparing with NULL selects no rows.
    const bool byIndex = path.kind == AccessPath::Kind::Index;
    std::string low, high;
    const auto encode = [&](const Expr* e, std::string& out) {
        if (!e) return true;
        const Value& v = operandValue(*e, outer);
        if (isNull(v)) return false;
        out = byIndex ? encodeKey(v) : encodeRowId(std::get<int64_t>(v));
        return true;
    };
    if (!encode(path.equal ? path.equal : path.low, low)) return;
    if (!encode(path.equal ? path.equal : path.high, high)) return;
    // NULLs come first in an index; skip them when there is only an upper bound.
    if (byIndex && low.empty()) low = std::string(1, '\x01');

    BTree searched(*pager_, byIndex ? path.index->root : t.root);
    for (auto c = searched.seek(low); c.valid(); c.next()) {
        // Index keys end with the row number, so only the leading part is compared.
        if (!high.empty() && c.key().substr(0, high.size()) > high) return;
        const int64_t rowId = decodeRowId(c.key());
        Row row;
        if (byIndex) {
            const auto stored = tree.get(encodeRowId(rowId));
            if (!stored) throw DbError("database corrupt: index points to a missing row");
            row = decodeRow(*stored);
        } else {
            row = decodeRow(c.value());
        }
        if (!visit(rowId, row)) return;
    }
}

Result Database::select(SelectStmt& s, bool explainOnly) {
    const Table& left = table(s.table);
    const Table* right = s.join ? &table(s.join->table) : nullptr;
    if (right == &left) throw DbError("a table cannot be joined with itself");

    std::vector<BoundColumn> columns = bind(left);
    if (right)
        for (const BoundColumn& c : bind(*right)) columns.push_back(c);

    // ON and WHERE filter the same way (INNER JOIN), so all conditions go into one list.
    std::vector<const Expr*> conditions;
    if (s.join) {
        resolveExpr(*s.join->on, columns);
        splitAnd(s.join->on.get(), conditions);
    }
    if (s.where) {
        resolveExpr(*s.where, columns);
        splitAnd(s.where.get(), conditions);
    }

    Result result;
    std::vector<size_t> selected;
    if (s.countStar) {
        result.columns = {"count(*)"};
    } else if (s.columns.empty()) {
        for (size_t i = 0; i < columns.size(); i++) selected.push_back(i);
    } else {
        for (const ColumnName& name : s.columns) selected.push_back(resolveColumn(name, columns));
    }
    for (size_t i : selected) result.columns.push_back(columns[i].name);
    std::optional<size_t> orderColumn;
    if (s.orderBy) orderColumn = resolveColumn(s.orderBy->column, columns);

    const AccessPath leftPath = choosePath(left, 0, conditions, columns);
    AccessPath rightPath;
    if (right) rightPath = choosePath(*right, left.columns.size(), conditions, columns);
    if (explainOnly) {
        result.columns = {"plan"};
        result.rows.push_back({leftPath.description});
        if (right) result.rows.push_back({"NESTED LOOP " + rightPath.description});
        if (orderColumn && !s.countStar) result.rows.push_back({"SORT " + columns[*orderColumn].name});
        return result;
    }

    // Conditions that involve only the left table are checked before touching the right one.
    const auto usesOnlyLeft = [&](const auto& self, const Expr& e) -> bool {
        if (e.kind == ExprKind::Column) return e.columnIndex < left.columns.size();
        return (!e.left || self(self, *e.left)) && (!e.right || self(self, *e.right));
    };
    std::vector<const Expr*> leftConditions, joinedConditions;
    for (const Expr* c : conditions)
        (usesOnlyLeft(usesOnlyLeft, *c) ? leftConditions : joinedConditions).push_back(c);
    const auto passes = [](const std::vector<const Expr*>& list, const Row& row) {
        return std::all_of(list.begin(), list.end(),
                           [&](const Expr* c) { return evaluate(*c, row) == Truth::True; });
    };

    int64_t count = 0;
    std::vector<Row> found;
    const auto project = [&](const Row& row) {
        Row out;
        for (size_t i : selected) out.push_back(row[i]);
        return out;
    };
    // Without sorting we can stop once LIMIT is reached. false: end the scan.
    const auto accept = [&](const Row& row) {
        if (s.countStar) {
            count++;
            return true;
        }
        found.push_back(orderColumn ? row : project(row));
        return orderColumn || !s.limit || static_cast<int64_t>(found.size()) < *s.limit;
    };
    if (s.limit != 0) {
        scan(left, leftPath, {}, [&](int64_t, Row& row) {
            if (!passes(leftConditions, row)) return true;
            if (!right) return accept(row);
            bool more = true;
            scan(*right, rightPath, row, [&](int64_t, Row& other) {
                Row joined = row;
                joined.insert(joined.end(), other.begin(), other.end());
                if (passes(joinedConditions, joined)) more = accept(joined);
                return more;
            });
            return more;
        });
        if (s.countStar) found.push_back({count});
    }
    if (orderColumn && !s.countStar) {
        std::stable_sort(found.begin(), found.end(), [&](const Row& a, const Row& b) {
            const int c = compareValues(a[*orderColumn], b[*orderColumn]);
            return s.orderBy->descending ? c > 0 : c < 0;
        });
        if (s.limit && static_cast<int64_t>(found.size()) > *s.limit)
            found.resize(static_cast<size_t>(*s.limit));
        for (Row& row : found) row = project(row);
    }
    result.rows = std::move(found);
    return result;
}

// Collects the rows to change first: modifying the tree during a scan would break the traversal.
std::vector<std::pair<int64_t, Row>> Database::matchingRows(const Table& t, Expr* where) {
    const std::vector<BoundColumn> columns = bind(t);
    std::vector<const Expr*> conditions;
    if (where) {
        resolveExpr(*where, columns);
        splitAnd(where, conditions);
    }
    std::vector<std::pair<int64_t, Row>> rows;
    scan(t, choosePath(t, 0, conditions, columns), {}, [&](int64_t rowId, Row& row) {
        if (!where || evaluate(*where, row) == Truth::True) rows.push_back({rowId, std::move(row)});
        return true;
    });
    return rows;
}

Result Database::update(UpdateStmt& s) {
    const Table& t = table(s.table);
    std::vector<std::pair<size_t, Value>> changes;
    for (Assignment& a : s.assignments) {
        const size_t column = resolveColumn({"", a.column}, bind(t));
        checkValue(t.columns[column], a.value);
        for (const auto& [other, value] : changes)
            if (other == column) throw DbError("column assigned twice: " + a.column);
        changes.push_back({column, a.value});
    }
    const auto rows = matchingRows(t, s.where.get());
    for (const auto& [rowId, oldRow] : rows) {
        Row row = oldRow;
        for (const auto& [column, value] : changes) row[column] = value;
        removeRow(t, rowId, oldRow);
        addRow(t, t.primaryKey ? std::get<int64_t>(row[*t.primaryKey]) : rowId, row);
    }
    Result result;
    result.affected = static_cast<int64_t>(rows.size());
    return result;
}

Result Database::remove(DeleteStmt& s) {
    const Table& t = table(s.table);
    const auto rows = matchingRows(t, s.where.get());
    for (const auto& [rowId, row] : rows) removeRow(t, rowId, row);
    Result result;
    result.affected = static_cast<int64_t>(rows.size());
    return result;
}

void Database::verify() {
    std::set<PageId> used = {0};
    const auto mark = [&](PageId id) {
        if (id >= pager_->pageCount() || !used.insert(id).second)
            throw DbError("database corrupt: page " + std::to_string(id) + " is used twice");
    };
    catalog().check(mark);
    for (const auto& [name, t] : tables_) {
        BTree(*pager_, t.root).check(mark);
        size_t rows = 0;
        scan(t, AccessPath{}, {}, [&](int64_t rowId, Row& row) {
            rows++;
            for (const Index& index : t.indexes)
                if (!BTree(*pager_, index.root).get(indexKey(row.at(index.column), rowId)))
                    throw DbError("database corrupt: row missing from index: " + index.name);
            return true;
        });
        for (const Index& index : t.indexes) {
            BTree tree(*pager_, index.root);
            tree.check(mark);
            size_t entries = 0;
            for (auto c = tree.first(); c.valid(); c.next()) entries++;
            if (entries != rows) throw DbError("database corrupt: extra entries in index: " + index.name);
        }
    }
    for (PageId id : pager_->freePages()) mark(id);
    if (used.size() != pager_->pageCount()) throw DbError("database corrupt: orphaned page");
}
