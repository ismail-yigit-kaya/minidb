#pragma once
#include <string>
#include <string_view>
#include <vector>

enum class TokenKind { Identifier, Number, String, Symbol, End };

struct Token {
    TokenKind kind;
    std::string text;
    size_t position;  // byte position in the SQL text, for error messages
};

// Splits SQL text into tokens. The last token is always End.
std::vector<Token> tokenize(std::string_view sql);
