#pragma once
#include <optional>
#include <string>

// Konsol farklarını gizler: her yerde UTF-8 metin okunur ve yazılır.
void setupConsole();
bool inputIsConsole();
std::optional<std::string> readLine();  // girişin sonunda boş döner
