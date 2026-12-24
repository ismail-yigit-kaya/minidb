#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <random>

#include "database.h"
#include "error.h"

// Fake disk: records every operation on both files in order, so we can rebuild
// what the disk would hold if the computer had lost power in the middle of any of them.
namespace {
struct Operation {
    int file;  // 0 = data, 1 = WAL
    enum { Write, Truncate, Sync } kind;
    uint64_t offset;
    std::vector<uint8_t> data;
};
struct Disk {
    std::vector<Operation> log;
    size_t failAt = SIZE_MAX;  // the operation with this number fails
};

class RecordingFile : public MemoryFile {
public:
    RecordingFile(Disk& disk, int file) : disk_(disk), file_(file) {}
    void write(uint64_t offset, const void* data, size_t length) override {
        const auto* p = static_cast<const uint8_t*>(data);
        record({file_, Operation::Write, offset, {p, p + length}});
        MemoryFile::write(offset, data, length);
    }
    void truncate(uint64_t length) override {
        record({file_, Operation::Truncate, length, {}});
        MemoryFile::truncate(length);
    }
    void sync() override { record({file_, Operation::Sync, 0, {}}); }

private:
    Disk& disk_;
    int file_;
    void record(Operation op) {
        if (disk_.log.size() >= disk_.failAt) throw DbError("fake disk error");
        disk_.log.push_back(std::move(op));
    }
};

void apply(File& file, const Operation& op, size_t length) {
    if (op.kind == Operation::Write) file.write(op.offset, op.data.data(), length);
    if (op.kind == Operation::Truncate) file.truncate(op.offset);
}

// If power were lost after the first `cut` operations: synced operations survive,
// while unsynced ones may be lost, cut short or missing a sector in the middle.
void crash(const Disk& disk, size_t cut, std::mt19937& random, File& data, File& wal) {
    size_t durable[2] = {0, 0};
    for (size_t i = 0; i < cut; i++)
        if (disk.log[i].kind == Operation::Sync) durable[disk.log[i].file] = i;
    const unsigned mode = random() % 3;  // 0: all arrived, 1: none arrived, 2: mixed
    for (size_t i = 0; i < cut; i++) {
        const Operation& op = disk.log[i];
        size_t length = op.data.size();
        if (i >= durable[op.file]) {
            if (mode == 1) continue;
            if (mode == 2 && random() % 2) continue;
            if (mode == 2 && random() % 2 && length) length = random() % length;
            if (mode == 2 && random() % 2) {
                // Disks may write sectors out of order: one sector keeps its old content (zero if new).
                File& file = op.file == 0 ? data : wal;
                const size_t hole = length ? random() % length / 512 * 512 : 0;
                const size_t holeEnd = std::min(hole + 512, length);
                file.write(op.offset, op.data.data(), hole);
                file.write(op.offset + holeEnd, op.data.data() + holeEnd, length - holeEnd);
                continue;
            }
        }
        apply(op.file == 0 ? data : wal, op, length);
    }
}

const PagerOptions kSmall{24, 60 * 1024};  // small cache and frequent checkpoints, to exercise everything

std::vector<Row> contents(Database& db) { return db.execute("SELECT * FROM t").rows; }

struct Workload {
    Disk disk;
    std::vector<std::vector<Row>> states;  // content after each committed transaction
    std::vector<size_t> acknowledged;      // number of disk operations when that state was acknowledged
};

// Creates the table, then runs random transactions.
void runWorkload(Workload& w, unsigned seed, int steps) {
    std::mt19937 random(seed);
    Database db(std::make_unique<RecordingFile>(w.disk, 0), std::make_unique<RecordingFile>(w.disk, 1), kSmall);
    db.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, a TEXT)");
    db.execute("CREATE INDEX i ON t (a)");
    const auto saved = [&](std::vector<Row> rows) {
        w.states.push_back(std::move(rows));
        w.acknowledged.push_back(w.disk.log.size());
    };
    saved({});
    int id = 0;
    for (int step = 0; step < steps; step++) {
        db.execute("BEGIN");
        for (int i = 0; i < 3; i++) {
            const std::string text = "'" + std::string(random() % 400, static_cast<char>('a' + random() % 26)) + "'";
            if (random() % 3) db.execute("INSERT INTO t VALUES (" + std::to_string(id++) + "," + text + ")");
            else db.execute("DELETE FROM t WHERE id < " + std::to_string(random() % (id + 1)) + " AND a > " + text);
        }
        if (random() % 5 == 0) {
            db.execute("ROLLBACK");
            continue;
        }
        auto rows = contents(db);
        db.execute("COMMIT");
        saved(std::move(rows));
    }
}

void checkRecovered(const Workload& w, size_t cut, std::unique_ptr<File> data, std::unique_ptr<File> wal) {
    Database db(std::move(data), std::move(wal), kSmall);
    db.verify();
    size_t last = 0;
    while (last + 1 < w.acknowledged.size() && w.acknowledged[last + 1] <= cut) last++;
    const auto rows = contents(db);
    // Either the last acknowledged state or the one being committed at the moment of the crash.
    const bool ok = rows == w.states[last] || (last + 1 < w.states.size() && rows == w.states[last + 1]);
    CHECK(ok);
}

void crashEverywhere(unsigned seed) {
    Workload w;
    runWorkload(w, seed, 100);
    std::mt19937 random(seed);
    CHECK(w.disk.log.size() > 200);
    // The scenario must include checkpoints: the WAL should be reset several times after setup.
    CHECK(std::count_if(w.disk.log.begin(), w.disk.log.end(),
                        [](const Operation& op) { return op.kind == Operation::Truncate; }) >= 5);
    for (size_t cut = w.acknowledged[0]; cut <= w.disk.log.size(); cut++) {
        CAPTURE(cut);
        auto data = std::make_unique<MemoryFile>(), wal = std::make_unique<MemoryFile>();
        crash(w.disk, cut, random, *data, *wal);
        checkRecovered(w, cut, std::move(data), std::move(wal));
    }
}
}  // namespace

TEST_CASE("crash: power loss at every disk operation (1)") { crashEverywhere(1); }
TEST_CASE("crash: power loss at every disk operation (2)") { crashEverywhere(2); }
TEST_CASE("crash: power loss at every disk operation (3)") { crashEverywhere(3); }
TEST_CASE("crash: power loss at every disk operation (4)") { crashEverywhere(4); }

TEST_CASE("crash: the WAL can be cut at any byte") {
    Disk disk;
    {
        // Use the log as it is now, before the destructor can run a checkpoint.
        Database db(std::make_unique<RecordingFile>(disk, 0), std::make_unique<RecordingFile>(disk, 1));
        db.execute("CREATE TABLE t (id INTEGER PRIMARY KEY)");
        const size_t before = disk.log.size();
        db.execute("INSERT INTO t VALUES (1)");
        const size_t after = disk.log.size();
        const size_t total = disk.log[before].data.size();
        CHECK(after == before + 2);  // one write, one sync
        for (size_t length = 0; length <= total; length += (length < 64 || length + 64 > total) ? 1 : 7) {
            auto data = std::make_unique<MemoryFile>(), wal = std::make_unique<MemoryFile>();
            for (size_t i = 0; i < before; i++)
                apply(disk.log[i].file == 0 ? static_cast<File&>(*data) : *wal, disk.log[i], disk.log[i].data.size());
            apply(*wal, disk.log[before], length);
            Database recovered(std::move(data), std::move(wal));
            CHECK(contents(recovered).size() == (length == total ? 1u : 0u));
        }
    }
}

TEST_CASE("crash: a single damaged WAL byte invalidates the transaction") {
    Disk disk;
    Database db(std::make_unique<RecordingFile>(disk, 0), std::make_unique<RecordingFile>(disk, 1));
    db.execute("CREATE TABLE t (id INTEGER PRIMARY KEY)");
    const size_t before = disk.log.size();
    db.execute("INSERT INTO t VALUES (1)");
    for (size_t at = 0; at < disk.log[before].data.size(); at += 13) {
        auto data = std::make_unique<MemoryFile>(), wal = std::make_unique<MemoryFile>();
        for (size_t i = 0; i < before; i++)
            apply(disk.log[i].file == 0 ? static_cast<File&>(*data) : *wal, disk.log[i], disk.log[i].data.size());
        Operation damaged = disk.log[before];
        damaged.data[at] ^= 1;
        apply(*wal, damaged, damaged.data.size());
        Database recovered(std::move(data), std::move(wal));
        CHECK(contents(recovered).empty());
    }
}

TEST_CASE("crash: the file still opens if its first open was interrupted") {
    Disk disk;
    { Database db(std::make_unique<RecordingFile>(disk, 0), std::make_unique<RecordingFile>(disk, 1)); }
    std::mt19937 random(1);
    for (int round = 0; round < 10; round++)
        for (size_t cut = 0; cut <= disk.log.size(); cut++) {
            auto data = std::make_unique<MemoryFile>(), wal = std::make_unique<MemoryFile>();
            crash(disk, cut, random, *data, *wal);
            Database db(std::move(data), std::move(wal));
            db.verify();
        }
}

TEST_CASE("disk error: the database shuts down and committed data survives") {
    Workload reference;
    runWorkload(reference, 5, 25);
    for (size_t failAt = reference.acknowledged[0]; failAt < reference.disk.log.size(); failAt += 3) {
        CAPTURE(failAt);
        Workload w;
        w.disk.failAt = failAt;
        try {
            runWorkload(w, 5, 25);
        } catch (const DbError&) {
        }
        auto data = std::make_unique<MemoryFile>(), wal = std::make_unique<MemoryFile>();
        std::mt19937 random(static_cast<unsigned>(failAt));
        crash(w.disk, w.disk.log.size(), random, *data, *wal);
        checkRecovered(reference, w.disk.log.size(), std::move(data), std::move(wal));
    }
}

TEST_CASE("an unrelated file is not mistaken for a database and damaged") {
    for (const size_t size : {size_t{10}, size_t{5000}}) {
        Disk disk;
        auto data = std::make_unique<RecordingFile>(disk, 0);
        const std::vector<uint8_t> bytes(size, 'x');
        data->MemoryFile::write(0, bytes.data(), bytes.size());
        CHECK_THROWS_AS(Database(std::move(data), std::make_unique<RecordingFile>(disk, 1)), DbError);
        CHECK(disk.log.empty());
    }
}

TEST_CASE("real file: persistence and locking") {
    const auto path = std::filesystem::temp_directory_path() / u8"minidb_testİğ.db";
    const auto clean = [&] {
        std::filesystem::remove(path);
        std::filesystem::remove(std::filesystem::path(path) += ".wal");
    };
    clean();
    {
        Database db(path);
        db.execute("CREATE TABLE t (a TEXT)");
        db.execute("INSERT INTO t VALUES ('İğdır')");
        CHECK_THROWS_AS(Database{path}, DbError);
    }
    {
        Database db(path);
        CHECK(contents(db) == std::vector<Row>{{std::string("İğdır")}});
        db.verify();
    }
    clean();
}
