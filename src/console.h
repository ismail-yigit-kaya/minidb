#pragma once
#include <optional>
#include <string>

// Hides console differences: text is read and written as UTF-8 everywhere.
void setupConsole();
bool inputIsConsole();
std::optional<std::string> readLine();  // returns empty at end of input
