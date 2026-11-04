// The UI layer (M17): the runtimes as text, and what the C++ and TS lowerings share. See ui_layer.hpp.
#include "ui_layer.hpp"

#include <cctype>
#include <utility>
#include <vector>

#include "ui_font.inc"

namespace molten {

const char* const kUiHeader =
#include "ui_runtime_cpp.inc"
    ;
const char* const kUiJs =
#include "ui_runtime_js.inc"
    ;
const char* const kUiFontDigest = MOLTEN_UI_FONT_DIGEST;
// The UI kit (M18): ui_kit.hpp as text (tools/ui_kit.mjs writes it), and molten.js's painter for it.
const char* const kUiKitCode =
#include "ui_kit.inc"
    ;
const char* const kUiKitJs =
#include "ui_kit_js.inc"
    ;

const char* const kUiPageJs = R"UI(// The UI layer (M17): its own canvas over the view, painted after the host's picture, at the window's own pixels so its
// text is crisp. Keys and clicks go to it first, as `ui` inputs the next tick plays: what a replay holds.
const layer = (() => {
  const over = document.createElement('canvas')
  over.id = 'ui'
  over.style.cssText = 'position: fixed; inset: 0; width: 100%; height: 100%; display: block; pointer-events: none;'
  document.body.insertBefore(over, document.getElementById('tell'))
  const c = over.getContext('2d')
  const queue = []
  const names = { ArrowUp: 'up', ArrowDown: 'down', ArrowLeft: 'left', ArrowRight: 'right', Enter: 'confirm', Space: 'confirm', Escape: 'back', Backspace: 'back' }
  addEventListener('keydown', (e) => {
    const name = names[e.code]
    if (!name) return
    e.preventDefault()
    if (!e.repeat) queue.push({ ui: name })
  })
  addEventListener('click', (e) => {
    const r = over.getBoundingClientRect()
    queue.push({ ui: 'point', x: Math.floor((e.clientX - r.left) * over.width / r.width), y: Math.floor((e.clientY - r.top) * over.height / r.height), w: over.width, h: over.height })
  })
  // World screens, from a plain camera standing back from the middle (the desktop app's, with no level): a panel as tall as
  // it's seen, facing the view.
  const look = (W, H) => {
    const eye = [0, 1.5, 8], k = 1 / Math.tan(Math.PI / 6), aspect = W / H
    return (x, y, z) => {
      const dx = x - eye[0], dy = y - eye[1], dz = eye[2] - z
      const w = Math.max(1e-6, dz)
      return [(dx * k / aspect / w * 0.5 + 0.5) * W, (0.5 - dy * k / w * 0.5) * H, w]
    }
  }
  let key = ''
  return {
    queue,
    take() { return queue.splice(0) },
    paint(g) {
      const W = Math.max(1, Math.round(innerWidth * devicePixelRatio)), H = Math.max(1, Math.round(innerHeight * devicePixelRatio))
      g.G.draw_ui(g.w, g.ui)/*KIT-PAGE*/
      const moving = g.ui.nodes.some((n, i) => (n.type === layer_ui.T.DIALOG && !g.ui.revealed(i)) || n.type === layer_ui.T.ALERT)
      const now = g.ui.doc_json() + '|' + g.ui.focus + '|' + g.ui.hidden + '|' + W + 'x' + H + '|' + (moving ? g.ui.ticks : '')
      if (now === key) return
      key = now
      if (over.width !== W || over.height !== H) over.width = W, over.height = H
      const img = layer_ui.image(W, H)
      const seen = look(W, H)
      for (const s of g.ui.screens) {
        if (s.target !== layer_ui.ON_WORLD || s.width <= 0 || g.ui.hidden) continue
        const sw = s.size_w > 0 ? s.size_w : 400, sh = s.size_h > 0 ? s.size_h : 240
        const top = seen(s.at[0] - s.width / 2, s.at[1] + s.width * sh / sw / 2, s.at[2]), bottom = seen(s.at[0] - s.width / 2, s.at[1] - s.width * sh / sw / 2, s.at[2])
        if (top[2] <= 0.05) continue
        const panel = g.ui.draw_panel(s.name, Math.max(16, Math.min(2048, Math.round(bottom[1] - top[1]))))
        if (!panel) continue
        const x0 = Math.round(top[0]), y0 = Math.round(top[1])
        for (let y = 0; y < panel.h; y += 1) {
          const ty = y0 + y
          if (ty < 0 || ty >= H) continue
          for (let x = 0; x < panel.w; x += 1) {
            const tx = x0 + x
            if (tx < 0 || tx >= W) continue
            const p = (y * panel.w + x) * 4, q = (ty * W + tx) * 4, keep = 255 - panel.px[p + 3]
            for (let k = 0; k < 4; k += 1) img.px[q + k] = panel.px[p + k] + ((img.px[q + k] * keep + 127) / 255 | 0)
          }
        }
      }
      g.ui.draw(img)
      // ImageData isn't premultiplied: each colour back over its alpha.
      const out = c.createImageData(W, H)
      const px = img.px, d = out.data
      for (let i = 0; i < px.length; i += 4) {
        const a = px[i + 3]
        if (a === 0) continue
        d[i] = Math.min(255, Math.round(px[i] * 255 / a)), d[i + 1] = Math.min(255, Math.round(px[i + 1] * 255 / a)), d[i + 2] = Math.min(255, Math.round(px[i + 2] * 255 / a)), d[i + 3] = a
      }
      c.putImageData(out, 0, 0)
    },
  }
})()
)UI";

namespace {

std::string put_marks(std::string text, const std::vector<std::pair<std::string, std::string>>& marks, bool kit) {
  for (const auto& [mark, with] : marks) {
    for (size_t at = text.find(mark); at != std::string::npos; at = text.find(mark, at + (kit ? with.size() : 0))) text.replace(at, mark.size(), kit ? with : "");
  }
  return text;
}

// What a kit game's layer has (M18), in place of molten_ui.hpp's marks. Every other game has the marks taken out, so its
// header is M17's, byte for byte.
const char* const kKitStateCpp = R"KIT(// M18: the game's UI kit (mol_kit), made from its theme, family and seed and kept by its key, so a seed made once is
  // made once. The editor link's `kit` lines can say another seed or family; the game, its tables and its digest never see it.
  mol_kit::Kit kit;
  bool kit_on = false, kit_said = false;
  int kit_family = 0, kit_version = 1;
  uint32_t kit_seed = 0, kit_game_seed = 0;
  int kit_game_family = 0, kit_game_version = 1;  // the theme's own, for the link's `kit game`
  int64_t kit_hits = 0;
  std::map<std::string, mol_kit::Kit> kits_made;
  mol_kit::Templates kit_templates;
  void kit_use(int family, uint32_t seed, int version) {
    kit_game_family = family, kit_game_seed = seed, kit_game_version = version;
    if (!kit_said) kit_family = family, kit_seed = seed, kit_version = version;
    const std::string key = mol_kit::kit_key(kit_version, kit_family, kit_seed, theme.v);
    if (kit_on && kit.key == key) return;
    auto it = kits_made.find(key);
    if (it == kits_made.end()) it = kits_made.emplace(key, mol_kit::make_kit(kit_family, kit_seed, kit_version, theme.v)).first;
    else kit_hits += 1;
    kit = it->second, kit_on = true;
  }
  // A widget's frame (part 0), a bar's fill (1) or a scroll's knob (2) from the kit: false when there's no kit.
  bool kit_piece(int part, const Node& d, Image& img, const Clip& clip, int x0, int y0, int x1, int y1) {
    if (!kit_on) return false;
    const bool focused = !d.id.empty() && d.id == focus;
    int piece = mol_kit::P_PANEL;
    if (part == 1) {
      double share = d.top > 0 ? d.amount / d.top : 0;
      if (!(share > 0)) share = 0;
      piece = share <= 0.25 ? mol_kit::P_BAR_LOW : mol_kit::P_BAR_FILL;
    } else if (part == 2) piece = mol_kit::P_KNOB;
    else if (d.type == TOOLTIP) piece = mol_kit::P_TOOLTIP;
    else if (d.type == ALERT) piece = mol_kit::P_ALERT;
    else if (d.type == BUTTON) piece = !d.enabled ? mol_kit::P_BUTTON_OFF : focused ? mol_kit::P_BUTTON_FOCUS : mol_kit::P_BUTTON;
    else if (d.type == SLOT) piece = focused ? mol_kit::P_SLOT_FOCUS : mol_kit::P_SLOT;
    else if (d.type == BAR) piece = mol_kit::P_BAR_TRACK;
    else if (d.type == DIALOG) piece = mol_kit::P_DIALOG;
    const mol_kit::Box box{clip.x0, clip.y0, clip.x1, clip.y1};
    mol_kit::draw_piece(img.px.data(), img.w, box, kit, kit_templates, piece, x0, y0, x1 - x0, y1 - y0, th(d).v, num_, den_);
    if (part == 0 && d.type == ALERT) {
      const int half = kit.icons[7].size * mol_kit::unit_of(num_, den_, 1) / 2;
      kit_icon(img, clip, d, 7, x0 - half, y0 - half);
    }
    return true;
  }
  void kit_icon(Image& img, const Clip& clip, const Node& d, int index, int x, int y) {
    mol_kit::draw_icon(img.px.data(), img.w, mol_kit::Box{clip.x0, clip.y0, clip.x1, clip.y1}, x, y, kit.icons[size_t(index)], mol_kit::unit_of(num_, den_, 1), mol_kit::ramps_of(th(d).v, kit.family));
  }
  // What a kit adds over a container: a divider under a dialog's title and a table's header, and a dialog's `play` mark
  // once all it says is shown.
  void kit_extra(Image& img, const Clip& clip, int n) {
    if (!kit_on) return;
    const Node& d = nodes[size_t(n)];
    if (d.type != DIALOG && d.type != TABLE) return;
    const Theme& t = th(d);
    const int pad = px(t.v[PAD]), gap = px(t.v[GAP]), inner = framed_node(d) ? pad : 0;
    const int cell = kit.pixel ? mol_kit::unit_of(num_, den_, 2) : mol_kit::unit_of(num_, den_, 1);
    const mol_kit::Box box{clip.x0, clip.y0, clip.x1, clip.y1};
    if (d.type == TABLE) {
      if (table_cols_.count(n) == 0 || table_cols_.at(n).empty()) return;
      mol_kit::draw_piece(img.px.data(), img.w, box, kit, kit_templates, mol_kit::P_DIVIDER, d.x + inner, d.y + inner + size_of(d, SMALL_SIZE) + gap / 2 - cell, d.w - inner * 2, 0, t.v, num_, den_);
      return;
    }
    for (int k : d.kids) {
      const Node& c = nodes[size_t(k)];
      if (c.type != TITLE || !c.placed) continue;
      mol_kit::draw_piece(img.px.data(), img.w, box, kit, kit_templates, mol_kit::P_DIVIDER, d.x + pad, c.y + c.h + gap / 2 - cell, d.w - pad * 2, 0, t.v, num_, den_);
      if (revealed(n)) {
        const int size = kit.icons[5].size * mol_kit::unit_of(num_, den_, 1);
        kit_icon(img, clip, d, 5, d.x + d.w - pad - size, c.y + (size_of(c, TITLE_SIZE) - size) / 2);
      }
      break;
    }
  }
  std::string kit_doc() const { return kit_on ? ",\"kit\":\"" + kit.digest + "\"" : std::string(); }
  )KIT";

const char* const kKitMethodsJs = R"KIT(kit_use(v, digest) {
      if (this.kit && this.kit.digest === digest) return
      this.kit = kit_from(v, digest)
    }
    kit_piece(part, d, img, clip, x0, y0, x1, y1) {
      if (!this.kit) return false
      const focused = d.id !== '' && d.id === this.focus
      let piece = P.PANEL
      if (part === 1) {
        let share = d.top > 0 ? d.amount / d.top : 0
        if (!(share > 0)) share = 0
        piece = share <= 0.25 ? P.BAR_LOW : P.BAR_FILL
      } else if (part === 2) piece = P.KNOB
      else if (d.type === T.TOOLTIP) piece = P.TOOLTIP
      else if (d.type === T.ALERT) piece = P.ALERT
      else if (d.type === T.BUTTON) piece = !d.enabled ? P.BUTTON_OFF : focused ? P.BUTTON_FOCUS : P.BUTTON
      else if (d.type === T.SLOT) piece = focused ? P.SLOT_FOCUS : P.SLOT
      else if (d.type === T.BAR) piece = P.BAR_TRACK
      else if (d.type === T.DIALOG) piece = P.DIALOG
      draw_piece(img, clip, this.kit, this.kit_templates, piece, x0, y0, x1 - x0, y1 - y0, this.th(d), this.num, this.den)
      if (part === 0 && d.type === T.ALERT) {
        const half = Math.trunc((this.kit.icons[7].size * unit_of(this.num, this.den, 1)) / 2)
        this.kit_icon(img, clip, d, 7, x0 - half, y0 - half)
      }
      return true
    }
    kit_icon(img, clip, d, index, x, y) {
      draw_icon(img, clip, x, y, this.kit.icons[index], unit_of(this.num, this.den, 1), ramps_of(this.th(d), this.kit.family))
    }
    kit_extra(img, clip, n) {
      if (!this.kit) return
      const N = this.nodes, d = N[n]
      if (d.type !== T.DIALOG && d.type !== T.TABLE) return
      const t = this.th(d)
      const pad = this.px(t[K.PAD]), gap = this.px(t[K.GAP]), inner = this.framed_node(d) ? pad : 0
      const cell = this.kit.pixel ? unit_of(this.num, this.den, 2) : unit_of(this.num, this.den, 1)
      if (d.type === T.TABLE) {
        if (!this.table_cols.has(n) || !this.table_cols.get(n).length) return
        draw_piece(img, clip, this.kit, this.kit_templates, P.DIVIDER, d.x + inner, d.y + inner + this.size_of(d, K.SMALL_SIZE) + Math.trunc(gap / 2) - cell, d.w - inner * 2, 0, t, this.num, this.den)
        return
      }
      for (const k of d.kids) {
        const c = N[k]
        if (c.type !== T.TITLE || !c.placed) continue
        draw_piece(img, clip, this.kit, this.kit_templates, P.DIVIDER, d.x + pad, c.y + c.h + Math.trunc(gap / 2) - cell, d.w - pad * 2, 0, t, this.num, this.den)
        if (this.revealed(n)) {
          const size = this.kit.icons[5].size * unit_of(this.num, this.den, 1)
          this.kit_icon(img, clip, d, 5, d.x + d.w - pad - size, c.y + Math.trunc((this.size_of(c, K.TITLE_SIZE) - size) / 2))
        }
        break
      }
    }
    kit_doc() { return this.kit ? ',"kit":"' + this.kit.digest + '"' : '' }
    )KIT";

bool layer_member(const Decl& m) {
  if (m.kind == DK::Widget || m.kind == DK::Style || m.kind == DK::UiOn) return true;
  for (const DeclP& k : m.members) {
    if (layer_member(*k)) return true;
  }
  return false;
}

}  // namespace

bool on_ui_layer(const Project& project) {
  for (const auto& module : project.modules) {
    for (const DeclP& d : module->decls) {
      if (d->kind == DK::Theme) return true;
      if (d->kind == DK::Screen && (!d->ui_on.empty() || !d->size_w.empty() || layer_member(*d))) return true;
    }
  }
  return false;
}

const Decl* ui_theme(const Project& project) {
  for (const auto& module : project.modules) {
    for (const DeclP& d : module->decls) {
      if (d->kind == DK::Theme) return d.get();
    }
  }
  return nullptr;
}

std::string ui_type(const Decl& m) {
  switch (m.kind) {
    case DK::Title: return "TITLE";
    case DK::Note: return "NOTE";
    case DK::Text: return "TEXT";
    case DK::Alert: return "ALERT";
    case DK::Button: return "BUTTON";
    case DK::Table: return "TABLE";
    case DK::List: return "LIST";
    case DK::Widget: {
      std::string out = m.name;
      for (char& c : out) c = char(c - 'a' + 'A');
      return out;
    }
    default: return "";
  }
}

std::string ui_part(const Decl& m, size_t index) {
  if (m.kind == DK::Widget && !m.bind.empty()) return m.bind;
  if ((m.kind == DK::Table || m.kind == DK::List) && !m.name.empty() && !m.cut_none) return m.name;
  std::string type = m.kind == DK::Widget ? m.name : ui_type(m);
  for (char& c : type) c = char(std::tolower(static_cast<unsigned char>(c)));
  return type + std::to_string(index);
}

int ui_anchor(const std::string& word) {
  static const char* const names[] = {"top_left", "top", "top_right", "left", "middle", "right", "bottom_left", "bottom", "bottom_right"};
  for (int i = 0; i < 9; i += 1) {
    if (word == names[i]) return i;
  }
  return 4;
}

int ui_key(const std::string& name) {
  static const char* const names[] = {"ink", "dim", "surface", "raised", "accent", "good", "bad", "line", "shade", "gap", "pad", "radius", "border", "text", "title", "small", "outline", "shadow"};
  for (int i = 0; i < 18; i += 1) {
    if (name == names[i]) return i;
  }
  return -1;
}

int ui_input(const std::string& name) {
  static const char* const names[] = {"up", "down", "left", "right", "confirm", "back"};
  for (int i = 0; i < 6; i += 1) {
    if (name == names[i]) return i;
  }
  return 7;
}

std::string ui_support_json(const std::string& cls) {
  if (cls == "tiles-8" || cls == "tiles-16") {
    const std::string cell = cls == "tiles-8" ? "8" : "16";
    return "{\"form\":\"tile-font\",\"font\":\"the machine's own tile font, capitals and digits, one tile a letter\",\"grid\":" + cell +
           ",\"keeps\":[\"screen\",\"title\",\"note\",\"text\",\"button\",\"menu\",\"bar\",\"dialog\",\"popup\",\"hud\",\"inventory\",\"alert\",\"focus\",\"navigation\"],"
           "\"drops\":[\"world\",\"panel\",\"tooltip\",\"outline\",\"shadow\",\"radius\",\"colour beyond the palette\"],\"lowered\":false}";
  }
  if (cls == "early-3d") {
    return "{\"form\":\"bitmap-font\",\"font\":\"the layer's vector font baked to one bitmap size\",\"keeps\":[\"screen\",\"title\",\"note\",\"text\",\"button\",\"menu\",\"bar\",\"dialog\",\"popup\",\"hud\",\"inventory\",\"alert\",\"tooltip\",\"focus\",\"navigation\"],"
           "\"drops\":[\"world\",\"panel\",\"outline\",\"scale beyond the bitmap's\"],\"lowered\":false}";
  }
  return std::string("{\"form\":\"vector\",\"font\":\"the layer's vector font, sha256 ") + kUiFontDigest + "\",\"keeps\":[\"all\"],\"drops\":[],\"lowered\":true}";
}

std::string ui_header(bool kit) {
  const std::string piece = "if (kit_piece(0, d, img, clip, d.x, d.y, d.x + d.w, d.y + d.h)) {} else ";
  return put_marks(kUiHeader,
                   {{"/*KIT-CODE*/", std::string("#define MOLTEN_UI_KIT 1  // The theme names a UI kit (M18): the link's `kit` lines.\n") + kUiKitCode + "\n"},
                    {"/*KIT-STATE*/", kKitStateCpp},
                    {"/*KIT:0*/", piece},
                    {"/*KIT:A*/", "if (d.type == ALERT && kit_piece(0, d, img, clip, d.x, d.y, d.x + d.w, d.y + d.h)) {} else "},
                    {"/*KIT:P*/", "if (framed_node(d) && d.type != ALERT && kit_piece(0, d, img, clip, d.x, d.y, d.x + d.w, d.y + d.h)) {} else "},
                    {"/*KIT:F*/", "if (kit_piece(1, d, img, clip, d.x + border, d.y + border, d.x + border + fill, d.y + d.h - border)) {} else "},
                    {"/*KIT:K*/", "if (kit_piece(2, d, img, clip, d.x + d.w - border - px(5), top, d.x + d.w - border - px(2), top + knob)) {} else "},
                    {"/*KIT-EXTRA*/", "kit_extra(img, clip, n);\n    "},
                    {"/*KIT-DOC*/", " + kit_doc()"}},
                   kit);
}

std::string ui_js(bool kit) {
  const std::string piece = "if (this.kit_piece(0, d, img, clip, d.x, d.y, d.x + d.w, d.y + d.h)) {} else ";
  return put_marks(kUiJs,
                   {{"/*KIT-CODE*/", kUiKitJs},
                    {"/*KIT-STATE*/", "this.kit = null\n      this.kit_templates = new Map()\n      "},
                    {"/*KIT-METHODS*/", kKitMethodsJs},
                    {"/*KIT:0*/", piece},
                    {"/*KIT:A*/", "if (d.type === T.ALERT && this.kit_piece(0, d, img, clip, d.x, d.y, d.x + d.w, d.y + d.h)) {} else "},
                    {"/*KIT:P*/", "if (this.framed_node(d) && d.type !== T.ALERT && this.kit_piece(0, d, img, clip, d.x, d.y, d.x + d.w, d.y + d.h)) {} else "},
                    {"/*KIT:F*/", "if (this.kit_piece(1, d, img, clip, d.x + border, d.y + border, d.x + border + fill, d.y + d.h - border)) {} else "},
                    {"/*KIT:K*/", "if (this.kit_piece(2, d, img, clip, d.x + d.w - border - this.px(5), top, d.x + d.w - border - this.px(2), top + knob)) {} else "},
                    {"/*KIT-EXTRA*/", "this.kit_extra(img, clip, n)\n      "},
                    {"/*KIT-DOC*/", " + this.kit_doc()"},
                    {"/*KIT-EXPORT*/", ", kit_cursor_css"}},
                   kit);
}

std::string ui_page_js(bool kit) {
  return put_marks(kUiPageJs, {{"/*KIT-PAGE*/", "\n      if (!this.cursor && g.ui.kit) this.cursor = layer_ui.kit_cursor_css(g.ui, Math.max(1, Math.round(devicePixelRatio)), document.body)"}}, kit);
}

bool on_ui_kit(const Project& project) {
  const Decl* theme = ui_theme(project);
  if (theme == nullptr) return false;
  for (const DeclP& m : theme->members) {
    if (m->name == "kit") return true;
  }
  return false;
}

int64_t ui_int(const std::string& spelling) {
  std::string t;
  for (char c : spelling) {
    if (c != '_') t += c;
  }
  int base = 10;
  size_t at = 0;
  if (t.size() > 2 && t[0] == '0' && (t[1] == 'x' || t[1] == 'X')) base = 16, at = 2;
  else if (t.size() > 2 && t[0] == '0' && (t[1] == 'b' || t[1] == 'B')) base = 2, at = 2;
  else if (t.size() > 2 && t[0] == '0' && (t[1] == 'o' || t[1] == 'O')) base = 8, at = 2;
  int64_t v = 0;
  for (size_t i = at; i < t.size(); i += 1) {
    const char c = char(std::tolower(static_cast<unsigned char>(t[i])));
    const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : 99;
    if (d >= base) return -1;
    if (v > (int64_t(1) << 56)) return -1;
    v = v * base + d;
  }
  return v;
}

std::string ui_run_main(const std::string& run_main, bool on_layer) {
  auto put = [&](std::string text, const std::string& mark, const std::string& with) {
    for (size_t at = text.find(mark); at != std::string::npos; at = text.find(mark, at + with.size())) text.replace(at, mark.size(), with);
    return text;
  };
  std::string out = run_main;
  out = put(out, "/*UI-GAME*/", on_layer ? "  mol_ui::Layer ui;  // The UI layer: focus, scroll and what's shut. Never in the digest.\n" : "");
  out = put(out, "/*UI-FNS*/",
            on_layer ? "// A replay's `ui` line goes to the UI layer as a player's input would. What it fires is applied as an action input, and\n"
                       "// the layer is built again from the world that leaves.\n"
                       "inline bool ui_input(Game& g, const mol::Json& j) {\n"
                       "  const int in = mol_ui::input_of(j.at(\"ui\").text);\n"
                       "  if (in == mol_ui::IN_NONE) return false;\n"
                       "  // A point is in the picture's pixels: `w` and `h` say how big it was (1280 by 720 when they're left out).\n"
                       "  if (in == mol_ui::IN_POINT) g.ui.layout(j.has(\"w\") ? int(j.at(\"w\").whole()) : 1280, j.has(\"h\") ? int(j.at(\"h\").whole()) : 720);\n"
                       "  for (const mol_ui::Fired& f : g.ui.route(in, int(j.at(\"x\").whole()), int(j.at(\"y\").whole()))) {\n"
                       "    const std::string value = f.value.empty() ? std::string(\"{}\") : f.value;\n"
                       "    mol::JsonReader read(value);\n"
                       "    if (!do_action(g.w, f.action, read.value())) return false;\n"
                       "    settle(g.w);\n"
                       "    molten_world::draw_ui(g.w, g.ui);\n"
                       "  }\n"
                       "  return true;\n"
                       "}\n\n"
                     : "");
  out = put(out, "/*UI-INPUT*/", on_layer ? "\n  else if (j.has(\"ui\")) known = ui_input(g, j);" : "");
  out = put(out, "/*UI-FRAME*/", on_layer ? "  g.ui.tick();\n  molten_world::draw_ui(g.w, g.ui);\n" : "");
  out = put(out, "/*UI-NAME*/", on_layer ? " + j.at(\"ui\").text" : "");
  return out;
}

}  // namespace molten
