#pragma once
#include <string>
#include <string_view>
#include <vector>

// Satır satır gelen girişi ';' ile biten komutlara böler. Tırnak içindeki ';' bölmez.
class StatementSplitter {
public:
    std::vector<std::string> feed(std::string_view line);
    bool pending() const;  // yarım kalmış komut var mı
    void clear();

private:
    std::string buffer_;
    bool inString_ = false;
};
