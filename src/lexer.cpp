#include "lexer.h"

#include "error.h"

namespace {
bool isDigit(char c) { return c >= '0' && c <= '9'; }

// 0x80 ve üstü baytlar UTF-8 harflerinin parçasıdır, bu yüzden adlarda serbesttir.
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
                throw DbError("geçersiz sayı (konum " + std::to_string(start) + ")");
            tokens.push_back({TokenKind::Number, std::string(sql.substr(start, i - start)), start});
        } else if (c == '\'') {
            std::string text;
            i++;
            while (true) {
                if (i >= sql.size())
                    throw DbError("kapanmayan metin (konum " + std::to_string(start) + ")");
                if (sql[i] == '\'') {
                    // Metin içinde iki tırnak ('') tek tırnak anlamına gelir.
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
                throw DbError("beklenmeyen karakter '" + std::string(1, c) + "' (konum " +
                              std::to_string(start) + ")");
            }
            tokens.push_back({TokenKind::Symbol, std::string(sql.substr(start, i - start)), start});
        }
    }
    tokens.push_back({TokenKind::End, "", sql.size()});
    return tokens;
}
