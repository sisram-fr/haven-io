// Modified by sqidram (2026) for Haven-io: file renamed and sorted by theme (project reorganisation).
// Modified by sqidram (2026) for Haven-io: tokenize() moved here from core/console (no Arduino code, unit tested).
#ifndef TOKENS_H
#define TOKENS_H
#include <vector>
#include <string>
using Tokens = std::vector<std::string>;

// Splits a command line on delim; empty parts are skipped ("stop  ABCD" gives 2 tokens).
void tokenize(const std::string &str, char delim, Tokens &out);
#endif
