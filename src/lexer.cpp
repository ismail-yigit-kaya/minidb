#include "lexer.h"

#include "error.h"

namespace {
bool isDigit(char c) { return c >= '0' && c <= '9'; }

// Bytes 0x80 and above are part of UTF-8 letters, so they are allowed in names.
bool isNameStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
           static_cast<unsigned char>(c) >= 0x80;
}
bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
}  // namespace

std::vector<Token> tokenize(std::string_view sql) {
    std::vector<Token> tokens;
    size_t i = 0;
    while (i < sql.size()) {
        const size_t start = i;
        const char c = sql[i];
        if (isSpace(c)) {
            i++;
        } else if (isNameStart(c)) {
            while (i < sql.size() && (isNameStart(sql[i]) || isDigit(sql[i]))) i++;
            tokens.push_back({TokenKind::Identifier, std::string(sql.substr(start, i - start)), start});
        } else if (isDigit(c)) {
            while (i < sql.size() && isDigit(sql[i])) i++;
            if (i < sql.size() && isNameStart(sql[i]))
                throw DbError("invalid number (position " + std::to_string(start) + ")");
            tokens.push_back({TokenKind::Number, std::string(sql.substr(start, i - start)), start});
        } else if (c == '\'') {
            std::string text;
            i++;
            while (true) {
                if (i >= sql.size())
                    throw DbError("unterminated string (position " + std::to_string(start) + ")");
                if (sql[i] == '\'') {
                    // Two quotes ('') inside a string stand for a single quote.
                    if (i + 1 < sql.size() && sql[i + 1] == '\'') {
                        text += '\'';
                        i += 2;
                        continue;
                    }
                    i++;
                    break;
                }
                text += sql[i++];
            }
            tokens.push_back({TokenKind::String, text, start});
        } else {
            const std::string_view two = sql.substr(i, 2);
            if (two == "<=" || two == ">=" || two == "!=" || two == "<>") {
                i += 2;
            } else if (std::string_view("(),;*-=<>.").find(c) != std::string_view::npos) {
                i++;
            } else {
                throw DbError("unexpected character '" + std::string(1, c) + "' (position " +
                              std::to_string(start) + ")");
            }
            tokens.push_back({TokenKind::Symbol, std::string(sql.substr(start, i - start)), start});
        }
    }
    tokens.push_back({TokenKind::End, "", sql.size()});
    return tokens;
}
