// `fmt --numbers`: rewrites what the number rules now refuse to the spelling that keeps today's result.
#pragma once
#include <string>

#include "tools.hpp"

namespace molten {

struct Args;

// Rewrites the file in place until nothing's left to fix. Returns how many changes it made. `stop`, when given, gets what still
// stops the file: every error when the project doesn't load, else the number errors in it that no rewrite covers.
int rewrite_numbers(const std::string& path, Items* stop = nullptr);

// `molten numbers ENTRY`: what the compiler worked out for each fn's result.
int run_numbers(const Args& a);

}  // namespace molten
