// The syntax tree. One Expr, one Stmt and one Decl shape, with a kind on each.
// The parser fills the syntax. The checker fills the fields marked "checker".
#pragma once
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "span.hpp"
#include "token.hpp"

namespace molten {

struct Type;
struct Decl;
struct Expr;
struct Stmt;
using ExprP = std::unique_ptr<Expr>;
using StmtP = std::unique_ptr<Stmt>;
using DeclP = std::unique_ptr<Decl>;

// Comments and spacing that belong to one line item, so `fmt` loses nothing.
struct Trivia {
  std::vector<Comment> leading;
  std::string trailing;
  bool blank_before = false;
  bool blank_after_comments = false;
};

enum class EK {
  Int,      // text is the spelling
  Float,    // text is the spelling
  Str,      // text is the spelling with quotes; parts hold interpolations
  Bool,     // text is true or false
  None,
  Self,
  Name,     // text
  Field,    // kids[0].text
  Index,    // kids[0][kids[1]]
  Call,     // kids[0](kids[1..]); arg_names lines up with the arguments
  Unary,    // text is - or !
  Binary,   // text is the operator
  If,       // kids: condition, then, else
  Paren,    // kids[0], kept because the author wrote it
  Fold,     // text is sum, product, list, join, least, most or fold; bind; kids: low, high, body. fold adds acc and kids[3], its start
  InRange,  // kids: value, low, high
  Arrow,    // bind => kids[0]
};

// What a name turned out to be. The lowering reads this, and it never looks names up again.
enum class Ref { Unknown, Local, Param, Member, Const, Fn, Builtin, Cast, Stub, Enum, State, Face, Recipe, Space, Action, Method, Build };

struct Expr {
  EK kind = EK::Name;
  Span span;
  std::string text;
  std::string bind;
  std::string acc;  // fold: the name of the value carried from turn to turn
  std::vector<ExprP> kids;
  std::vector<std::string> arg_names;
  std::vector<bool> arg_mut;  // Lines up with arg_names: written `mut x`, so this call may change x.
  std::vector<ExprP> parts;
  std::string word;  // checker: a conversion's word, as in `u8(x, wrap)`. Taken out of kids.

  const Type* type = nullptr;  // checker
  bool unwrap = false;         // checker: a checked optional read as its value
  bool receiver = false;       // checker: a call written value.name(...), passing the value first
  Ref ref = Ref::Unknown;      // checker
  Decl* decl = nullptr;        // checker
};

struct TypeRef {
  Span span;
  std::string name;  // Empty for arrays and lists.
  std::unique_ptr<TypeRef> elem;
  std::string size;  // Array length spelling, empty for a list.
  bool optional = false;
  // `int in low..high` and `real in low..high step s`, with what a write does and whether anything may round.
  ExprP low, high;  // A null high is `in 1..`: as far as the type goes.
  ExprP step;
  std::string write;  // wraps, saturates or empty
  bool exact = false;
};
using TypeRefP = std::unique_ptr<TypeRef>;

struct FieldInit {
  Span span;
  std::string name;
  ExprP value;  // Null for the shorthand `{ place }`, until the checker needs it.
};

struct Block {
  std::vector<StmtP> stmts;
  std::vector<Comment> closing;
};

enum class SK { Let, Return, If, For, Assign, Send, Spawn, End, Lose };

struct Stmt : Trivia {
  SK kind = SK::End;
  Span span;
  std::string name;  // let name, for name, send event, spawn kind
  ExprP a;           // let value, return value, if condition, for list, assign target, send target
  ExprP b;           // assign value
  Block then_block;  // if body, for body
  Block else_block;
  bool has_else = false;
  bool else_is_if = false;  // else_block holds one If, printed as `else if`.
  std::vector<FieldInit> fields;  // send, spawn
  Decl* wear = nullptr;  // checker: lose: the kind's `wear` line
  Decl* event = nullptr;  // checker: send, or the kind of a spawn
};

enum class DK {
  // Top level.
  Module, Use, Const, Anim, TypeStruct, TypeEnum, Fn, Recipe, Event, Face, Kind, Space, State, Screen, Always, Vector, Target, StubModule,
  // Members.
  Fix, Key, Tier, In, Art, Var, Let, Join, Rule, On, Draw, Show, Home, SpawnEach, Action, Pause,
  Title, Note, Tabs, Table, List, Alert, Button, Text, Each, Column, Cells, Keep, Item, Level, Identity, FaceField, Part, Entry, Wear,
  Require,  // `require NAME` in a target section: the game declares NAME on every target it reaches.
  LevelFile,  // `level "arena.level.json"`: the molten-level@1 file the game starts on. label is the path with quotes.
  // M16. `camera NAME KIND [on TARGET] [when COND] [blend N [EASE] | cut] [read] { FIELD: VALUE, ... }`: label is the kind,
  // target the target, cond the when, every the blend's ticks, bind its ease, rank "cut" when written, back for `read`, and
  // fields the params. `cameras KIND, KIND`: names, the kinds this game can use. cameras.hpp has the rest.
  Camera, Cameras,
  // The UI layer (M17). `theme { accent = 0xffb347 }`, one per game; `style NAME = VALUE` in a theme, screen or widget.
  Theme, Style,
  // A widget block or line in a screen: name is its word (menu, popup, bar...), bind its own name if written.
  Widget,
  UiOn,  // `on down = game.next()` in a screen or widget: name is the input, value what it fires.
  Override,   // In a kind or state with a `from`: `hp = 45`, `hp += 5`, `hp *= 2`, `hp in 10..60`. how is =, +=, *= or in; value,
              // and else_value the high end of a clamp. from.cpp makes them into the inherited member's value.
};

struct Param {
  Span span;
  std::string name;
  TypeRefP type;  // Null when the form leaves it out: `on hit(h)`, `home altitude(f)`, `item patch(cell)`.
  bool is_mut = false;  // `mut name: T`: the call changes this argument. Only a stub can say so.
  ExprP low, high;      // A recipe argument's range: `age: f64 in 0..90`.
  ExprP fallback;       // A recipe argument's default: `= 30`.
  const Type* resolved = nullptr;
};

struct Tab {
  std::string name;
  std::string label;
};

struct KeepLimit {
  Span span;
  std::string target;
  std::string count;
};

struct Decl : Trivia {
  DK kind = DK::Module;
  Span span;
  std::string name;
  bool stub = false;
  bool behaviour = false;  // A kind whose rows come only from persisted level attachments.
  bool shader = false;   // A fn the GPU runs, held to the render levels.
  int level = 1;
  bool has_params = false;

  std::vector<Param> params;  // fn, recipe, space, event, type, on, action, home, item
  TypeRefP type;              // const, var, in, key, face field
  TypeRefP ret;               // fn
  ExprP value;                // const, var, let, art, always, level, identity, title, button action...
  ExprP target;               // button's `at = ...` left side
  ExprP cond;                 // when
  ExprP every;                // rule every N
  Block body;                 // fn, rule, on, action
  std::vector<DeclP> members; // kind, screen, state, recipe, space, target, table, list
  std::vector<Comment> closing;
  // A screen on the UI layer: `on screen ANCHOR`, `on world at V width W`, `on panel "NAME"`, `size W by H`. ui_on is
  // empty for a screen that doesn't say. A widget's count is its rows or columns, as written.
  std::string ui_on, ui_anchor, ui_panel, size_w, size_h, count;
  ExprP width;
  Decl* ui_action = nullptr;  // checker: a button's or slot's state action
  std::string filter;  // `target where FILTER`: the filter as written, spaces made single. name is "where".

  // Clauses on draw and show.
  bool draw_space = false;
  ExprP at;
  std::string tier;  // The old spelling, `tier core|feature|detail`: a member line, or a clause on draw, show, table and list.
  Span tier_span;

  // Weight: how true this piece must stay on each pipeline, 0 (core) to 4 (extra), and `need`. See weights.hpp.
  // Written as a leading word (`close var score: i64 = 0`, `core need fn shadow(m: Mesh)`), or by a group around it
  // (`extra { ... }`). -1 is not written here: the piece takes its parent's, and with none it's core.
  int weight = -1;
  bool need = false;
  Span weight_span;     // The leading word.
  int group = 0;        // Members of one `extra { ... }` group share a number, so fmt writes the group back.
  int group_weight = -1;
  bool group_need = false;
  Span group_span;
  Trivia group_trivia;                // On a group's first member: the comments above the group line, and after its `{`.
  std::vector<Comment> group_closing; // On a group's last member: comments before its `}`.
  Span extent;          // From the first token to the last, so a problem can be matched to the piece it's in.
  std::string rank;
  ExprP else_value;

  Decl* home_stub = nullptr;        // checker: home: the `Home.name` stub it answers
  std::string save;                 // var ... save "name", with quotes
  std::string label;                // column, button, vector path: spelling with quotes
  std::vector<FieldInit> fields;    // join, spawn each
  std::vector<std::string> names;   // enum members
  std::vector<KeepLimit> keeps;     // keep
  std::vector<Tab> tabs;            // tabs
  std::string bind;                 // each's name, wear's var
  ExprP key;                        // each's key
  ExprP off;                        // button off
  bool back = false;                // button back
  bool cut_none = false;            // table none, list none
  bool whole = false;               // a target cut that replaces the piece, not part of it
  bool paused = false;              // rule ... paused: it runs while the game is paused, and only then
  // A trigger: an `on` with words after its event, as `on enter(region "gate") trigger "Open gate" folder "Doors" off when C`.
  // region is the region's name, with quotes, for `on enter(region "x")` and `on leave(region "x")`; trigger_name and
  // trigger_folder are as written, with quotes; an `off` one is checked as written and never runs.
  std::string region, trigger_name, trigger_folder;
  bool trigger_off = false;
  bool hidden = false;              // Made by the compiler from triggers (triggers.cpp): never printed, outlined or graphed.
  bool aside = false;               // An `on` triggers.cpp lowered into a hidden rule, or an `off` one: nothing checks or lowers it.
  std::vector<Stmt*> moved;         // A region `on`: its statements, now in the hidden rule, for the graph to read.
  Expr* moved_cond = nullptr;       // And its `when`.

  // fix: value is the path, target what replaces it, fields its options.
  // part: name is the path, key its `each` list, value its code, label its file, names its tags,
  // fields its plain values, target its `on`. show: value is the path, bind and target its `where`.
  std::vector<Expr*> entry_args;    // checker: show: one per recipe parameter, null where it's left open
  std::vector<bool> entry_each;     // checker: show: this argument takes every value
  std::vector<std::string> entry_path;  // checker: show: the part path, tag or nothing
  std::string entry_tail;           // checker: show: art, rule, var, or nothing
  std::string entry_tail_name;      // checker: show: the rule's or var's name
  Expr* entry_index = nullptr;      // checker: show: gun[0]'s 0
  Decl* entry_recipe = nullptr;     // checker: show
  Decl* join_face = nullptr;        // checker: join: the face it fills
  Decl* entry_kind = nullptr;       // checker: show: the kind joined to the recipe by name
  bool entry_tag = false;           // checker: show: entry_path names a tag, not a path
  const Type* vtype = nullptr;  // checker: this member's value type
  int visit = 0;                // checker: 0 new, 1 working, 2 done
  std::vector<Decl*> reads;     // checker: const and fn this piece reads
  Decl* owner = nullptr;        // checker: the kind, state or screen this member is in
  Decl* cut = nullptr;          // checker: the target cut this member came from

  // `from` (M21): `kind Marine from Unit { ... }`, and a state or recipe. base is the name as written. from.cpp expands
  // the block before anything is checked: written keeps the members as written (what fmt prints), and members becomes
  // the base's members with this block's changes made, so every lowering sees an ordinary kind. A new syntax field on
  // Decl, Expr, Stmt or TypeRef needs a line in from.cpp's clone too.
  std::string base;
  Span base_span;
  std::string how;                  // An override's =, +=, *= or in.
  bool expanded = false;            // from.cpp: members is the expanded list, written the source's.
  std::vector<DeclP> written;
  Decl* base_decl = nullptr;        // from.cpp: the block this one derives from.
  Decl* inherited = nullptr;        // from.cpp: an expanded member: the base's member it was copied from; null for its own.
  Decl* origin_kind = nullptr;      // from.cpp: an expanded member: the block whose line last set it.
  std::vector<Decl*> overrides;     // from.cpp: an expanded member: this block's override lines that changed it.
};

struct Module {
  std::string name;   // space.terrain
  std::string short_name;  // terrain
  std::vector<DeclP> decls;
  std::vector<Comment> closing;  // Comments after the last declaration.
  int file = 0;
};

}  // namespace molten
