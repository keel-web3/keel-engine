// The checker's shared state. Its methods live in the check_*.cpp files.
#pragma once
#include <functional>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "ast.hpp"
#include "diag.hpp"
#include "project.hpp"
#include "types.hpp"

namespace molten {

enum class Where { Value, Fn, Rule, On, Action, Always };

struct Local {
  std::string name;
  const Type* type;
  bool is_param;
  bool has_bounds = false;  // A let: what's known about the value it was given.
  Bounds bounds;
};

// Everything about the place being checked. Lazily worked-out lets save and restore it.
struct Ctx {
  Module* module = nullptr;
  Decl* owner = nullptr;  // kind, state, screen, recipe or space
  Decl* cut = nullptr;    // the target cut, inside one
  Decl* piece = nullptr;  // the const or fn whose reads are being recorded
  Decl* row_face = nullptr;  // inside `.where(...)`, the face whose columns are in scope
  Where where = Where::Value;
  bool sim = true;  // false inside a screen
  bool live = false;  // A rule or an on: the one place `now` and `entropy()` are read, when the game isn't deterministic.
  std::vector<Local> locals;
  std::vector<size_t> scopes;
  std::vector<std::string> facts;  // Paths known not to be none.
};

class Checker {
 public:
  // Per name, every declaration of it, one per module at most. named() picks the one a file can reach.
  using NameTable = std::map<std::string, std::vector<Decl*>>;

  Checker(Project& project, Diagnostics& diags) : p_(project), d_(diags), t_(*project.types) {}
  void run();

 private:
  // Symbols (check_symbols.cpp).
  void collect();
  void collect_module(Module& m);
  void declare(NameTable& table, Decl& d);
  Decl* named(const NameTable& table, const std::string& name, const Span& at);
  Decl* any_named(const NameTable& table, const std::string& name) const;
  bool uses_module(Module& from, Module& home) const;
  Decl* face_key(Decl& face);                     // The key of the kind that joins this face, as the lowerings find it.
  bool face_here(Decl& face, const Span& at, bool read_only = false);  // Only behaviour expression reads may import a face; joins stay owned.
  const Type* resolve(const TypeRef& ref);
  const Type* param_type(Param& p);
  const Type* decl_type(Decl& d);
  void banned_decl(const std::string& name, const Span& span);
  bool banned_use(const std::string& name, const Span& span, bool field);
  bool live_read(bool clock, const Span& span);  // `now` (clock) or `entropy()`: true when it's refused, and says why.
  std::string place_name() const;                // What's being checked, in words: "a fn", "a recipe", "a let".
  Decl* find_member(const std::string& name) const;
  Decl* find_in(Decl* block, const std::string& name) const;
  const Type* member_type(Decl& m);
  const Type* infer(Decl& m);
  Ctx ctx_for(Decl* owner, Decl* cut, Module* module);
  Decl* stub_fn(const std::string& name, const Span& at);
  void reach(Decl& d, const Span& at);
  void check_parts(Decl& recipe);
  void check_entry(Decl& d);
  void check_lose(Stmt& s);
  void check_wear(Decl& m);
  Decl* recipe_of_art(Decl& art);
  Decl* kind_of_recipe(Decl& recipe, Decl& entry);
  Module* used_module(const std::string& short_name);
  bool known_namespace(const std::string& name) const;
  void note_read(Decl* d);
  void const_cycles();

  // Expressions (check_expr.cpp).
  const Type* check(Expr& e, const Type* want = nullptr);
  const Type* expect(Expr& e, const Type* want);  // check, then require the type
  void coerce(Expr& e, const Type* have, const Type* want);
  void settle(Expr& e, const Type* type);
  const Type* settled(Expr& e, const Type* want = nullptr);  // check, then give flexible numbers a default
  void default_type(Expr& e);
  void condition(Expr& e);
  const Type* apply_facts(Expr& e, const Type* type);
  const Type* check_name(Expr& e, const Type* want);
  const Type* check_field(Expr& e);
  const Type* field_of(Expr& e, const Type* base);
  const Type* check_index(Expr& e);
  const Type* check_binary(Expr& e, const Type* want);
  const Type* check_arith(Expr& e, const Type* want);
  const Type* check_bits(Expr& e, const Type* want);
  const Type* check_power(Expr& e, const Type* want);
  const Type* check_equal(Expr& e);
  const Type* check_order(Expr& e);
  const Type* check_if(Expr& e, const Type* want);
  const Type* check_fold(Expr& e, const Type* want);
  const Type* check_carry(Expr& e, const Type* want);
  bool has_none_member(const Type* t) const;
  const Type* join_numbers(Expr& l, Expr& r, const Span& span, const Type* want);
  const Type* range_of(Expr& low, Expr& high);
  void literal_range(Expr& e, const Type* type, bool negated = false);
  bool bound_value(const std::string& name) const;

  // Calls (check_call.cpp).
  const Type* check_call(Expr& e, const Type* want);
  const Type* call_field(Expr& e);
  const Type* call_builtin(Expr& e, const std::string& name, const Type* want);
  const Type* call_query(Expr& e, const Type* base, const std::string& method);
  const Type* call_decl(Expr& e, Decl& target, size_t skip_params, Ref ref);
  Decl* type_fn(const Type& type, const std::string& method, const Span& span);
  const Type* build_value(Expr& e, const std::string& name);
  void check_args(Expr& call, std::vector<Param>& params, size_t skip_params);
  bool arg_count(Expr& e, size_t count, const std::string& name);

  // Numbers (check_numbers.cpp).
  const Type* check_cast(Expr& e, const Type* cast);
  const Type* range_type(const TypeRef& ref);
  void track_range(Expr& e, const Type*& type);
  bool holds_range(const Type* t) const { return t != nullptr && t->kind == TK::Int && t->ranged; }
  void note_return(const Expr& value);
  bool rounds(const Expr& e) const;
  void write_rules(Expr& e, const Type* want);
  bool cast_is_exact(const Expr& x, const Type* to);
  bool fold_int(const Expr& e, Exact& out, int depth = 0) const;
  bool fold_walk(const Expr& e, Exact& out, int depth) const;
  bool fold_exact(const Expr& e, Exact& out) const;
  bool fold_span(const Expr& e, Bounds& out) const;
  int span_walk(const Expr& e, Bounds& out, int depth) const;
  const Bounds* ranged(const Decl* d) const;
  void value_only(const Expr& e) const;
  void narrow(const Span& at, const std::string& why, const std::function<bool()>& holds) const;
  Bounds bounds(const Expr& e) const;
  bool wraps_before_widening(const Expr& e, const Type* to) const;
  void narrow_sum(const Expr& e, const Type* to);
  void shift_count(const Expr& e, const Type* type);
  bool literal_exact(const Expr& e, const Type* type) const;
  void literal_held(const Expr& e, const Type* type);
  void folded_fits(const Expr& e, const Type* type);
  bool count_is_zero(const Expr& e) const;
  void number_fix(const Span& span, const std::string& text);
  void insert_before_close(const Span& call, const std::string& text);

  // Statements (check_stmt.cpp).
  void block(Block& b);
  void statement(Stmt& s);
  void assign(Expr& target, Expr* value, const Span& span);
  void send(Stmt& s);
  Decl* spawn_fields(const Span& span, const std::string& kind, std::vector<FieldInit>& fields);
  bool event_fields(Stmt& s, Decl& event, bool to_row);
  void declare_local(const std::string& name, const Type* type, bool is_param, const Span& span);
  void push_scope() { c_.scopes.push_back(c_.locals.size()); }
  void pop_scope();
  bool returns_always(const Block& b) const;
  ExprP shorthand(const FieldInit& f);


  // Declarations (check_decl.cpp).
  void check_module(Module& m);
  void check_top(Decl& d);
  void check_kind(Decl& d);
  void check_state(Decl& d);
  void check_screen(Decl& d);
  void check_recipe(Decl& d);
  void check_space(Decl& d);
  void check_target(Decl& d);
  void check_fn(Decl& d);
  void check_const(Decl& d);
  void check_member(Decl& m);
  void check_rule(Decl& m);
  void no_mut(Decl& d);
  void check_on(Decl& m);
  void check_action(Decl& m);
  void check_draw(Decl& m);
  void check_table(Decl& m);
  void check_button(Decl& m);
  void check_widget(Decl& m);
  void check_style(Decl& m);
  void check_theme(Decl& d);
  int themes_ = 0;  // theme declarations seen: a game has one
  void check_join(Decl& m);
  void check_home(Decl& m);
  void check_tier(Decl& d);
  void check_levels(Decl& d);
  void check_shader(Decl& d);
  void unique_members(Decl& d);
  void rule_only_copies(Decl& m);
  void pool_or_lod(const std::string& name, const Span& span);

  Project& p_;
  Diagnostics& d_;
  Types& t_;
  Ctx c_;
  bool loose_literal_ = false;  // Settling the literal in a `near`: it's said how it rounds.
  mutable std::vector<const Decl*>* folding_ = nullptr;  // The consts the fold under way has read.
  mutable bool range_hit_ = false;  // The fold under way stopped at a const read as a range.
  mutable bool trying_ = false;     // A break is being tried narrower: nothing it checks is noted.
  const char* value_why_ = nullptr;  // What a fold that needs a const's value is for, when it's a type's.

  NameTable types_, kinds_, faces_, events_, states_, screens_, recipes_, spaces_;
  std::map<std::string, Decl*> stub_fns_, stub_consts_;
  std::map<int, Module*> file_module_;
  std::map<std::string, Decl*> module_names_;  // terrain.hash
  std::map<std::string, Module*> modules_;     // By short name.
  std::map<Decl*, Module*> decl_home_;         // Which module declared a type.
  std::set<std::string> stub_modules_;
  std::set<std::string> stub_namespaces_;
  std::map<std::string, Decl*> target_cuts_;
};

// Facts a condition proves about paths, when it's true or when it's false.
void facts_of(const Expr& cond, bool truth, std::vector<std::string>& out);
std::string path_of(const Expr& e);

}  // namespace molten
