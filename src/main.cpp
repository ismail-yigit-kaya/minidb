#include <filesystem>
#include <iostream>

#include "console.h"
#include "database.h"
#include "error.h"
#include "splitter.h"

static void print(const Result& result) {
    if (!result.columns.empty()) {
        for (size_t i = 0; i < result.columns.size(); i++) std::cout << (i ? " | " : "") << result.columns[i];
        std::cout << '\n';
        for (const Row& row : result.rows) {
            for (size_t i = 0; i < row.size(); i++) std::cout << (i ? " | " : "") << toDisplay(row[i]);
            std::cout << '\n';
        }
    } else if (result.affected) {
        std::cout << *result.affected << " satır etkilendi\n";
    } else {
        std::cout << "Tamam\n";
    }
    std::cout.flush();
}

static int runShell(Database& db, bool interactive) {
    StatementSplitter splitter;
    while (true) {
        if (interactive) std::cout << (splitter.pending() ? "   ...> " : "minidb> ") << std::flush;
        const auto line = readLine();
        if (!line) break;
        std::vector<std::string> commands;
        if (!splitter.pending() && *line == ".exit") return 0;
        if (!splitter.pending() && *line == ".check") commands = {*line};
        else commands = splitter.feed(*line);
        for (const std::string& command : commands) {
            try {
                if (command == ".check") {
                    db.verify();
                    std::cout << "Veritabanı sağlam" << std::endl;
                } else {
                    print(db.execute(command));
                }
            } catch (const DbError& error) {
                std::cerr << "Hata: " << error.what() << std::endl;
                // Betikte devam etmek tehlikeli: kalan komutlar geri alınan işlemin dışında çalışırdı.
                if (!interactive) return 1;
                break;
            }
        }
    }
    if (splitter.pending()) {
        std::cerr << "Hata: son komut ';' ile bitmiyor, çalıştırılmadı" << std::endl;
        return 1;
    }
    return 0;
}

static int run(int argc, const std::filesystem::path& path) {
    setupConsole();
    if (argc > 2) {
        std::cerr << "Kullanım: minidb [dosya.db]" << std::endl;
        return 2;
    }
    try {
        const bool interactive = inputIsConsole();
        const auto db = argc == 2 ? std::make_unique<Database>(path) : Database::inMemory();
        if (interactive) {
            std::cout << "MiniDB. Komutlar ';' ile biter. Denetim: .check, çıkış: .exit\n";
            if (argc < 2) std::cout << "Dosya verilmedi: veriler yalnızca bellekte, çıkınca silinir.\n";
        }
        return runShell(*db, interactive);
    } catch (const std::exception& error) {
        std::cerr << "Hata: " << error.what() << std::endl;
        return 1;
    }
}

#ifdef _WIN32
int wmain(int argc, wchar_t** argv) { return run(argc, argc > 1 ? argv[1] : L""); }
#else
int main(int argc, char** argv) { return run(argc, argc > 1 ? argv[1] : ""); }
#endif
