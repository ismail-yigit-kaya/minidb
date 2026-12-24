// Ölçümler. Kullanım: minidb_bench [klasör]
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <random>

#include "database.h"

using Clock = std::chrono::steady_clock;

// İşi üç kez ölçer ve ortancayı verir (saniyedeki işlem sayısı).
template <typename Work>
static double perSecond(int operations, Work work) {
    std::vector<double> rates;
    for (int run = 0; run < 3; run++) {
        const auto start = Clock::now();
        for (int i = 0; i < operations; i++) work();
        rates.push_back(operations / std::chrono::duration<double>(Clock::now() - start).count());
    }
    std::sort(rates.begin(), rates.end());
    return rates[1];
}

int main(int argc, char** argv) {
    const std::filesystem::path folder = argc > 1 ? argv[1] : std::filesystem::temp_directory_path();
    const auto path = folder / "minidb_bench.db";
    const auto clean = [&] {
        std::filesystem::remove(path);
        std::filesystem::remove(std::filesystem::path(path) += ".wal");
    };
    clean();
    constexpr int kRows = 100000;
    {
        Database db(path);
        db.execute("CREATE TABLE t (id INTEGER PRIMARY KEY, n INTEGER, ad TEXT)");
        std::mt19937 random(1);
        const auto start = Clock::now();
        db.execute("BEGIN");
        for (int i = 0; i < kRows; i++)
            db.execute("INSERT INTO t VALUES (" + std::to_string(i) + "," + std::to_string(i * 7919LL % kRows) +
                       ",'isim " + std::to_string(i) + "')");
        db.execute("COMMIT");
        const double seconds = std::chrono::duration<double>(Clock::now() - start).count();
        std::printf("toplu_ekleme %.0f\n", kRows / seconds);

        const auto lookup = [&](const char* column) {
            const auto r = db.execute(std::string("SELECT ad FROM t WHERE ") + column + " = " +
                                      std::to_string(random() % kRows));
            if (r.rows.size() != 1) std::abort();
        };
        std::printf("anahtarla_arama %.0f\n", perSecond(50000, [&] { lookup("id"); }));
        std::printf("tam_tarama %.1f\n", perSecond(20, [&] { lookup("n"); }));
        db.execute("CREATE INDEX i ON t (n)");
        std::printf("indeksle_arama %.0f\n", perSecond(50000, [&] { lookup("n"); }));
        int next = kRows;
        std::printf("tekli_commit %.0f\n", perSecond(300, [&] {
                        db.execute("INSERT INTO t VALUES (" + std::to_string(next++) + ",0,'x')");
                    }));
    }
    clean();
}
