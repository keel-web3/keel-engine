// The UI layer (M17): the runtimes as text, and what the C++ and TS lowerings share. See ui_layer.hpp.
#include "ui_layer.hpp"

#include <cctype>

#include "ui_font.inc"

namespace molten {

const char* const kUiHeader =
#include "ui_runtime_cpp.inc"
    ;
const char* const kUiJs =
#include "ui_runtime_js.inc"
    ;
const char* const kUiFontDigest = MOLTEN_UI_FONT_DIGEST;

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
      g.G.draw_ui(g.w, g.ui)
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
