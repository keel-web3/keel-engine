// One error type with a stable code, one line of why and a fix. The catalog is src/errors.inc.
#pragma once

#include <stdexcept>
#include <string>
#include <string_view>

namespace keel::generate {

class Error : public std::runtime_error {
 public:
  Error(std::string code, std::string why, std::string fix, std::string detail);
  const std::string& code() const { return code_; }
  const std::string& why() const { return why_; }
  const std::string& fix() const { return fix_; }
  /** {"code","why","fix","detail"}, one line. */
  std::string json() const;

 private:
  std::string code_, why_, fix_, detail_;
};

/** Throws the catalog's error for `code`, with what was being looked at. */
[[noreturn]] void fail(std::string_view code, std::string detail = {});

}  // namespace keel::generate
