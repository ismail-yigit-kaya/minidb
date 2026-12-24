#pragma once
#include <string>
#include <string_view>
#include <vector>

enum class TokenKind { Identifier, Number, String, Symbol, End };

struct Token {
    TokenKind kind;
    std::string text;
    size_t position;  // SQL metnindeki bayt konumu, hata mesajları için
};

// SQL metnini parçalara ayırır. Son parça her zaman End'dir.
std::vector<Token> tokenize(std::string_view sql);
