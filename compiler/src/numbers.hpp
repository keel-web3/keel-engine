// `fmt --numbers`: rewrites what the number rules now refuse to the spelling that keeps today's result.
#pragma once
#include <string>

namespace molten {

struct Args;

// Rewrites the file in place until nothing's left to fix. Returns how many changes it made.
int rewrite_numbers(const std::string& path);

// `molten numbers ENTRY`: what the compiler worked out for each fn's result.
int run_numbers(const Args& a);

}  // namespace molten
