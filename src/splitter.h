#pragma once
#include <string>
#include <string_view>
#include <vector>

// Splits input that arrives line by line into statements ending in ';'. A ';' inside quotes does not split.
class StatementSplitter {
public:
    std::vector<std::string> feed(std::string_view line);
    bool pending() const;  // is there an unfinished statement
    void clear();

private:
    std::string buffer_;
    bool inString_ = false;
};
