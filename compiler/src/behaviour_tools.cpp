#include "behaviour_tools.hpp"
#include "behaviour_runtime.hpp"
#include "check.hpp"
#include "json.hpp"
#include "project_file.hpp"
#include "target.hpp"
#include "triggers.hpp"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <set>
#include <sstream>

namespace molten {
std::string diagnostic_json(const Diagnostic&, const std::string&, const char*);
namespace {
using mol_behaviour::get;
LJ str(const std::string& s) { return mol_behaviour::str<LJ>(s); }
LJ obj(std::vector<std::pair<std::string,LJ>> fields) { return mol_behaviour::object<LJ>(std::move(fields)); }
LJ arr(std::vector<LJ> values) { LJ j; j.kind=LJ::Arr; j.items=std::move(values); return j; }
LJ boolean(bool value) { LJ j; j.kind=LJ::Bool; j.yes=value; return j; }
LJ num(unsigned long long value) { LJ j; j.kind=LJ::Num; j.text=std::to_string(value); return j; }
void put(LJ& j, const std::string& name, LJ value) {
  for (auto& f:j.fields) if(f.first==name){f.second=std::move(value);return;}
  j.fields.emplace_back(name,std::move(value));
}
std::string entry_of(const Args& a) {
  if(!a.plain.empty()) return a.plain[0];
  ProjectFile layout=find_project_file("."); return layout.found && layout.error.empty()?layout.entry:"";
}
void find_level(Project& p) {
  if(!p.level_path.empty()) return;
  for(const auto& m:p.modules) for(const auto& d:m->decls) if(d->kind==DK::LevelFile){
    p.level_path=(std::filesystem::path(p.files[size_t(m->file)].path).parent_path()/d->label.substr(1,d->label.size()-2)).string();
    read_source(p.level_path,p.level_text); return;
  }
}
}

bool is_behaviour_op(const LJ& op) {
  const std::string name=get(op,"op").text;
  return name=="attach-behaviour" || name=="detach-behaviour" || name=="reorder-behaviour" || name=="set-behaviour-field" || name=="reset-behaviour-field" || name=="_restore-behaviour-level";
}

std::string apply_behaviour_op(const Project& p, Level& level, LJ& op) {
  const std::string name=get(op,"op").text;
  if(name=="attach-behaviour") {
    if(!mol_behaviour::keys(op,{"op","owner","behaviour","fields","id"}) || !op.find("owner") || !op.find("behaviour") || !op.find("fields")) return "attach-behaviour takes owner, behaviour, fields and optional id";
    LJ id=get(op,"id");
    std::set<unsigned long long> ids;
    for(const auto& row:level.behaviours) ids.insert((unsigned long long)mol_behaviour::number(get(row,"id")));
    if(!op.find("id")){unsigned long long next=1;while(ids.count(next))++next;if(next>0xffffffffULL)return "no attachment id remains";id=num(next);put(op,"id",id);}
    if(!mol_behaviour::u32(id,true))return "id is a nonzero u32";
    if(ids.count((unsigned long long)mol_behaviour::number(id)))return "duplicate attachment id";
    LJ row=obj({{"schema",str("molten-behaviour@1")},{"id",id},{"behaviour",get(op,"behaviour")},{"owner",get(op,"owner")},{"fields",get(op,"fields")}});
    if(std::string why=mol_behaviour::shape(row);!why.empty())return why;
    level.behaviours.push_back(std::move(row));level.behaviours_present=true;return "";
  }
  if(name=="detach-behaviour" && !mol_behaviour::keys(op,{"op","id"}))return "detach-behaviour takes id only";
  if(name=="reorder-behaviour" && !mol_behaviour::keys(op,{"op","id","index"}))return "reorder-behaviour takes id and index";
  if(name=="set-behaviour-field" && (!mol_behaviour::keys(op,{"op","id","field","value"}) || !op.find("value")))return "set-behaviour-field takes id, field and value";
  if(name=="reset-behaviour-field" && !mol_behaviour::keys(op,{"op","id","field"}))return "reset-behaviour-field takes id and field";
  const LJ& id=get(op,"id");if(!mol_behaviour::u32(id,true))return "id is a nonzero u32";
  auto it=std::find_if(level.behaviours.begin(),level.behaviours.end(),[&](const LJ& a){return mol_behaviour::same_key(id,get(a,"id"));});
  if(it==level.behaviours.end())return "there is no attachment with that id";
  if(name=="detach-behaviour"){level.behaviours.erase(it);return "";}
  if(name=="reorder-behaviour"){
    const LJ& index=get(op,"index");if(!mol_behaviour::u32(index) || mol_behaviour::number(index)>=level.behaviours.size())return "index is a zero-based attachment position";
    const size_t to=size_t(mol_behaviour::number(index));LJ row=std::move(*it);level.behaviours.erase(it);level.behaviours.insert(level.behaviours.begin()+to,std::move(row));return "";
  }
  const LJ schema=behaviour_schema(p);
  const LJ* behaviour=mol_behaviour::named(get(schema,"behaviours"),get(*it,"behaviour").text);
  const LJ& field=get(op,"field");
  if(field.kind!=LJ::Str || !behaviour || !mol_behaviour::named(get(*behaviour,"fields"),field.text))return "field is a declared mutable behaviour field";
  LJ fields=get(*it,"fields");
  if(name=="set-behaviour-field")put(fields,field.text,get(op,"value"));
  else fields.fields.erase(std::remove_if(fields.fields.begin(),fields.fields.end(),[&](const auto& f){return f.first==field.text;}),fields.fields.end());
  put(*it,"fields",std::move(fields));return "";
}

int route_behaviour_edit(Args a) {
  if(a.plain.size()!=2 || !a.bad.empty())return run_edit(a);
  std::string text=a.plain[1];
  if(text.size()>1 && text[0]=='@')text=read_file(text.substr(1));
  if(text=="-"){std::stringstream input;input<<std::cin.rdbuf();text=input.str();}
  LJ op;std::string why;
  if(!parse_lj(text,op,why) || !is_behaviour_op(op)){a.plain[1]=text;return run_edit(a);}
  Project p;Diagnostics d;
  if(load_project({a.plain[0]},p,d))check_project(p,d);
  find_level(p);
  if(p.level_path.empty())return tool_error(Code::MOL1603,a.plain[0],"the game has no level for behaviour edits",a.json);
  a.opts["entry"]=a.plain[0];
  return level_edit(a,p.level_path,text);
}

void check_behaviour_lowering(Project& p, Diagnostics& diags) {
  if (!has_behaviours(p) || !diags.empty()) return;
  Module* entry = nullptr;
  for (const auto& m : p.modules) {
    if (!entry && p.files[size_t(m->file)].requested) entry = m.get();
    for (const auto& d : m->decls) if (d->kind == DK::LevelFile) entry = m.get();
  }
  if (!entry) return;
  Reached reached = reach_from(p, *entry, whole_game_entry(*entry));
  reached.tools = true;
  std::vector<Module*> order{entry}; std::map<Module*, LoweredCpp> lowered;
  lower_all(p, reached, order, lowered);
  for (Module* m : order) {
    for (const auto& error : lowered[m].problems) diags.add(error.code, error.span, error.message);
    for (const auto& error : lowered[m].skipped) diags.add(Code::MOL0601, error.span, error.piece + ": " + error.reason);
  }
  behaviour_source_diagnostics(p, diags);
}

int run_behaviours(const Args& a) {
  if(!a.bad.empty() || a.plain.size()>1)return usage("behaviours takes ENTRY and --json",a.json);
  const std::string entry=entry_of(a);if(entry.empty())return usage("behaviours needs an entry or molten.json entry",a.json);
  set_active_section(a.target);
  Project p;Diagnostics d;const bool loaded=load_project({entry},p,d);
  if(loaded){check_project(p,d);check_behaviour_lowering(p,d);}
  find_level(p);
  LJ root;std::string why;parse_lj(p.level_text,root,why);
  LJ schema=behaviour_schema(p);
  std::vector<LJ> modules,files,attachments;
  for(const auto& m:p.modules)modules.push_back(obj({{"name",str(m->name)},{"file",str(p.files[size_t(m->file)].path)},{"requested",boolean(p.files[size_t(m->file)].requested)},{"external",boolean(p.files[size_t(m->file)].external)}}));
  for(size_t i=0;i<p.files.size();++i){std::string name;for(const auto& m:p.modules)if(size_t(m->file)==i)name=m->name;files.push_back(obj({{"file",str(p.files[i].path)},{"module",name.empty()?LJ{}:str(name)},{"parsed",boolean(!name.empty())},{"requested",boolean(p.files[i].requested)},{"external",boolean(p.files[i].external)}}));}
  for(const LJ& a:get(root,"behaviours").items){
    LJ attached=a;std::vector<LJ> values;
    const LJ* b=mol_behaviour::named(get(schema,"behaviours"),get(a,"behaviour").text);
    if(b)for(const LJ& f:get(*b,"fields").items){
      const LJ* override=get(a,"fields").find(get(f,"name").text);
      LJ value=f;put(value,"overridden",boolean(override!=nullptr));put(value,"override",override?*override:LJ{});
      put(value,"effectiveKnown",boolean(override!=nullptr || get(f,"defaultKnown").yes));
      put(value,"effective",override?mol_behaviour::logical(*override,get(f,"type")):get(f,"default"));values.push_back(std::move(value));
    }
    put(attached,"values",arr(std::move(values)));attachments.push_back(std::move(attached));
  }
  const Items problems=all_errors(p,d);std::vector<LJ> diagnostics;
  for(const auto& item:problems){
    std::vector<const LJ*> owners;
    for(const LJ& a:get(root,"behaviours").items){
      const std::string context=mol_behaviour::context(a);
      bool matches=item.first.message.find(context)!=std::string::npos;
      if(!matches && item.first.code!=Code::MOL1602 && item.first.code!=Code::MOL1603)for(const auto& other:problems)if(other.first.code==Code::MOL1602 && other.second==item.second && other.first.span.line==item.first.span.line && other.first.message.find(context)!=std::string::npos)matches=true;
      if(matches)owners.push_back(&a);
    }
    auto add=[&](const LJ* owner){LJ row;std::string error;parse_lj(diagnostic_json(item.first,item.second,"error"),row,error);put(row,"owner",owner?get(*owner,"owner"):LJ{});put(row,"attachmentId",owner?get(*owner,"id"):LJ{});diagnostics.push_back(std::move(row));};
    if(owners.empty())add(nullptr);else for(const LJ* owner:owners)add(owner);
  }
  const bool clean=loaded && problems.empty();
  put(schema,"ok",boolean(clean));put(schema,"canPlay",boolean(clean));put(schema,"entry",str(entry));put(schema,"level",p.level_path.empty()?LJ{}:str(p.level_path));put(schema,"modules",arr(std::move(modules)));put(schema,"files",arr(std::move(files)));put(schema,"attachments",arr(std::move(attachments)));put(schema,"diagnostics",arr(std::move(diagnostics)));
  std::printf("%s\n",write_lj(schema).c_str());return clean?0:1;
}
}
