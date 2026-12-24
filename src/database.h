#pragma once
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "ast.h"
#include "btree.h"
#include "planner.h"

struct Result {
    std::vector<std::string> columns;  // yalnızca satır döndüren komutlarda doludur
    std::vector<Row> rows;
    std::optional<int64_t> affected;   // INSERT, UPDATE ve DELETE'te doludur
};

// SQL komutlarını çalıştırır. Her veritabanını aynı anda tek bir Database nesnesi kullanır.
class Database {
public:
    explicit Database(const std::filesystem::path& path, PagerOptions options = {});
    Database(std::unique_ptr<File> data, std::unique_ptr<File> wal, PagerOptions options = {});
    static std::unique_ptr<Database> inMemory();

    // Hatada DbError fırlatır ve açık işlemi tamamen geri alır.
    Result execute(std::string_view sql);
    bool inTransaction() const { return pager_->inTransaction(); }

    // Ağaçları, indeksleri ve sayfa kullanımını denetler. Bozuksa DbError fırlatır.
    void verify();

private:
    std::unique_ptr<Pager> pager_;
    std::map<std::string, Table> tables_;

    using RowVisitor = std::function<bool(int64_t rowId, Row& row)>;  // false dönerse tarama durur

    void initialize();
    void loadCatalog();
    BTree catalog() { return BTree(*pager_, pager_->catalogRoot()); }
    Table& table(const std::string& name);
    void requireFreeName(const std::string& name);

    Result run(Statement& statement);
    Result createTable(const CreateTableStmt& s);
    Result createIndex(const CreateIndexStmt& s);
    Result dropTable(const DropTableStmt& s);
    Result insert(InsertStmt& s);
    Result select(SelectStmt& s, bool explainOnly);
    Result update(UpdateStmt& s);
    Result remove(DeleteStmt& s);

    // Yolun gösterdiği satırları gezer. outer: JOIN'de soldaki tablonun satırı.
    void scan(const Table& t, const AccessPath& path, const Row& outer, const RowVisitor& visit);
    std::vector<std::pair<int64_t, Row>> matchingRows(const Table& t, Expr* where);
    void addRow(const Table& t, int64_t rowId, const Row& row);
    void removeRow(const Table& t, int64_t rowId, const Row& row);
};
