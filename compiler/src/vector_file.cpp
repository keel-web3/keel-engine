#include "vector_file.hpp"

#include <fstream>
#include <map>
#include <sstream>

namespace molten {

namespace {

// The JSON a vector file uses: strings with no escapes, plain numbers, true, false, lists and objects.
class Reader {
 public:
  explicit Reader(const std::string& text) : s_(text) {}

  struct Node {
    VectorValue value;
    std::map<std::string, Node> fields;
    bool is_object = false;
  };

  bool document(Node& out) {
    if (!value(out)) return false;
    space();
    if (at_ != s_.size()) return fail("text after the end of the file");
    return true;
  }

  std::string error;

 private:
  bool fail(const std::string& why) {
    if (error.empty()) error = why + " at byte " + std::to_string(at_);
    return false;
  }

  void space() {
    while (at_ < s_.size() && (s_[at_] == ' ' || s_[at_] == '\n' || s_[at_] == '\r' || s_[at_] == '\t')) at_ += 1;
  }

  bool string(std::string& out) {
    at_ += 1;
    size_t end = s_.find('"', at_);
    if (end == std::string::npos) return fail("a string doesn't close");
    out = s_.substr(at_, end - at_);
    if (out.find('\\') != std::string::npos) return fail("escapes aren't allowed");
    at_ = end + 1;
    return true;
  }

  bool value(Node& out) {
    space();
    if (at_ == s_.size()) return fail("the file ends early");
    char c = s_[at_];
    if (c == '"') {
      out.value.kind = VectorValue::Text;
      return string(out.value.text);
    }
    if (c == '[') return list(out);
    if (c == '{') return object(out);
    if (s_.compare(at_, 4, "true") == 0 || s_.compare(at_, 5, "false") == 0) {
      out.value.kind = VectorValue::Bool;
      out.value.text = c == 't' ? "true" : "false";
      at_ += c == 't' ? 4 : 5;
      return true;
    }
    size_t start = at_;
    if (c == '-') at_ += 1;
    while (at_ < s_.size() && s_[at_] >= '0' && s_[at_] <= '9') at_ += 1;
    if (at_ == start || (c == '-' && at_ == start + 1)) return fail("expected a value");
    out.value.kind = VectorValue::Number;
    out.value.text = s_.substr(start, at_ - start);
    return true;
  }

  bool list(Node& out) {
    at_ += 1;
    out.value.kind = VectorValue::List;
    space();
    if (at_ < s_.size() && s_[at_] == ']') {
      at_ += 1;
      return true;
    }
    while (true) {
      Node item;
      if (!value(item)) return false;
      if (item.is_object) return fail("a list holds values, not objects, here");
      out.value.items.push_back(std::move(item.value));
      space();
      if (at_ < s_.size() && s_[at_] == ',') {
        at_ += 1;
        continue;
      }
      if (at_ < s_.size() && s_[at_] == ']') {
        at_ += 1;
        return true;
      }
      return fail("a list needs , or ]");
    }
  }

  bool object(Node& out) {
    at_ += 1;
    out.is_object = true;
    space();
    if (at_ < s_.size() && s_[at_] == '}') {
      at_ += 1;
      return true;
    }
    while (true) {
      space();
      if (at_ == s_.size() || s_[at_] != '"') return fail("expected a field name");
      std::string name;
      if (!string(name)) return false;
      space();
      if (at_ == s_.size() || s_[at_] != ':') return fail("a field needs :");
      at_ += 1;
      Node item;
      if (name == "cases") {
        if (!cases(item)) return false;
      } else if (!value(item)) {
        return false;
      }
      out.fields[name] = std::move(item);
      space();
      if (at_ < s_.size() && s_[at_] == ',') {
        at_ += 1;
        continue;
      }
      if (at_ < s_.size() && s_[at_] == '}') {
        at_ += 1;
        return true;
      }
      return fail("an object needs , or }");
    }
  }

 public:
  std::vector<VectorCase> found;

 private:
  // cases is a list of { "in": [...], "out": value }.
  bool cases(Node&) {
    space();
    if (at_ == s_.size() || s_[at_] != '[') return fail("cases is a list");
    at_ += 1;
    space();
    if (at_ < s_.size() && s_[at_] == ']') {
      at_ += 1;
      return true;
    }
    while (true) {
      Node one;
      space();
      if (at_ == s_.size() || s_[at_] != '{') return fail("a case is an object");
      if (!object(one)) return false;
      auto in = one.fields.find("in");
      auto result = one.fields.find("out");
      if (in == one.fields.end() || result == one.fields.end() || in->second.value.kind != VectorValue::List) {
        return fail("case " + std::to_string(found.size()) + " needs \"in\", a list, and \"out\"");
      }
      VectorCase c;
      c.in = in->second.value.items;
      c.out = result->second.value;
      found.push_back(std::move(c));
      space();
      if (at_ < s_.size() && s_[at_] == ',') {
        at_ += 1;
        continue;
      }
      if (at_ < s_.size() && s_[at_] == ']') {
        at_ += 1;
        return true;
      }
      return fail("cases needs , or ]");
    }
  }

  const std::string& s_;
  size_t at_ = 0;
};

}  // namespace

bool read_vector_file(const std::string& path, VectorFile& out, std::string& error) {
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    out.missing = true;
    error = "can't open it";
    return false;
  }
  std::stringstream buffer;
  buffer << in.rdbuf();
  std::string text = buffer.str();
  Reader reader(text);
  Reader::Node root;
  if (!reader.document(root)) {
    error = reader.error;
    return false;
  }
  if (!root.is_object || root.fields.count("cases") == 0) {
    error = "it needs a \"cases\" field";
    return false;
  }
  out.cases = std::move(reader.found);
  return true;
}

bool hex_bits(const std::string& text) {
  if (text.size() != 18 || text.compare(0, 2, "0x") != 0) return false;
  for (size_t i = 2; i < text.size(); i += 1) {
    char c = text[i];
    if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
  }
  return true;
}

}  // namespace molten
