// SHA-256 (FIPS 180-4), no dependencies. [private]
#pragma once
#include <string>
#include <string_view>

std::string sha256Hex(std::string_view data);
