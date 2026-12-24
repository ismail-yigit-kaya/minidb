#include "splitter.h"

static bool isBlank(const std::string& s) { return s.find_first_not_of(" \t\r\n;") == std::string::npos; }

std::vector<std::string> StatementSplitter::feed(std::string_view line) {
    std::vector<std::string> statements;
    for (char c : line) {
        buffer_ += c;
        // The '' escape toggles the state twice, so we end up still inside the string.
        if (c == '\'') inString_ = !inString_;
        if (c == ';' && !inString_) {
            if (!isBlank(buffer_)) statements.push_back(buffer_);
            buffer_.clear();
        }
    }
    if (!isBlank(buffer_)) buffer_ += '\n';
    else buffer_.clear();
    return statements;
}

bool StatementSplitter::pending() const { return !buffer_.empty(); }

void StatementSplitter::clear() {
    buffer_.clear();
    inString_ = false;
}
