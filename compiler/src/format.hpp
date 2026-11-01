// The one canonical format. Printing a formatted file gives the same bytes.
#pragma once
#include <string>

#include "ast.hpp"

namespace molten {

std::string format_module(const Module& module);
std::string format_expr(const Expr& e);
std::string format_type(const TypeRef& t);
// One declaration's own line, without a body or members: what `outline` shows.
std::string format_header(const Decl& d);

}  // namespace molten
