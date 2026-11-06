#include "outline.hpp"

#include "format.hpp"
#include "json.hpp"

namespace molten {

namespace {

const char* kind_name(DK kind) {
  switch (kind) {
    case DK::Module: return kModuleWord;
    case DK::Use: return "use";
    case DK::Const: return "const";
    case DK::TypeStruct:
    case DK::TypeEnum: return "type";
    case DK::Fn: return "fn";
    case DK::Recipe: return "recipe";
    case DK::Event: return "event";
    case DK::Face: return "face";
    case DK::Kind: return "kind";
    case DK::Space: return "space";
    case DK::State: return "state";
    case DK::Screen: return "screen";
    case DK::Always: return "always";
    case DK::Wear: return "wear";
    case DK::Vector: return "vector";
    case DK::Target: return "target";
    case DK::StubModule: return "stub module";
    case DK::Key: return "key";
    case DK::Tier: return "tier";
    case DK::In: return "in";
    case DK::Art: return "art";
    case DK::Var: return "var";
    case DK::Let: return "let";
    case DK::Join: return "join";
    case DK::Rule: return "rule";
    case DK::On: return "on";
    case DK::Draw: return "draw";
    case DK::Show: return "show";
    case DK::Home: return "home";
    case DK::SpawnEach: return "spawn";
    case DK::Action: return "action";
    case DK::Pause: return "pause";
    case DK::Title: return "title";
    case DK::Note: return "note";
    case DK::Tabs: return "tabs";
    case DK::Table: return "table";
    case DK::List: return "list";
    case DK::Alert: return "alert";
    case DK::Button: return "button";
    case DK::Text: return "text";
    case DK::Each: return "each";
    case DK::Column: return "column";
    case DK::Cells: return "cells";
    case DK::Keep: return "keep";
    case DK::Item: return "item";
    case DK::Level: return "level";
    case DK::Identity: return "identity";
    case DK::FaceField: return "field";
    case DK::Part: return "part";
    case DK::Entry: return "show";
    case DK::Override: return "override";
    case DK::Theme: return "theme";
    case DK::Style: return "style";
    case DK::Widget: return "widget";
    case DK::UiOn: return "on";
    default: break;
  }
  return "";
}

void text_of(const Decl& d, int depth, std::string& out) {
  out += std::string(static_cast<size_t>(depth) * 2, ' ') + format_header(d) + (d.base.empty() ? "" : " from " + d.base) + "\n";
  for (const DeclP& m : d.members) {
    if (!m->hidden) text_of(*m, depth + 1, out);
  }
}

std::string json_of(const Decl& d) {
  std::string out = "{\"kind\":" + json_string(d.behaviour ? "behaviour" : kind_name(d.kind));
  if (!d.name.empty()) out += ",\"name\":" + json_string(d.name);
  out += ",\"line\":" + std::to_string(d.span.line);
  out += ",\"sig\":" + json_string(format_header(d));
  if (!d.base.empty()) out += ",\"from\":" + json_string(d.base);
  if (d.vtype != nullptr) out += ",\"type\":" + json_string(d.vtype->name);
  if (!d.members.empty()) {
    out += ",\"members\":[";
    bool any = false;
    for (size_t i = 0; i < d.members.size(); i += 1) {
      if (d.members[i]->hidden) continue;
      out += (any ? "," : "") + json_of(*d.members[i]);
      any = true;
    }
    out += "]";
  }
  return out + "}";
}

}  // namespace

const Decl* find_declaration(const Project& project, const std::string& name, std::string& file) {
  for (const auto& m : project.modules) {
    for (const DeclP& d : m->decls) {
      if (d->name == name && d->kind != DK::Use && d->kind != DK::Target) {
        file = project.files[m->file].path;
        return d.get();
      }
    }
  }
  return nullptr;
}

std::string outline_text(const Decl& d) {
  std::string out;
  text_of(d, 0, out);
  return out;
}

std::string outline_json(const Decl& d, const std::string& file) {
  std::string body = json_of(d);
  return "{\"file\":" + json_string(file) + "," + body.substr(1) + "\n";
}

}  // namespace molten
