// The camera's options and saved state as JSON, for whoever holds them that way: a world's config and its snapshot. Inline, because keel_camera
// doesn't need codec (json lives there) and this keeps it so; a library including this header must link keel_codec itself.
#pragma once

#include <cmath>
#include <stdexcept>
#include <string>

#include "keel/camera.hpp"
#include "keel/json.hpp"

namespace keel::camera {

using json::Value;

inline void take(const Value& o, std::string_view key, double& out) {
  if (const Value* v = o.find(key))
    if (v->is_number()) out = v->as_number();
}
inline void take(const Value& o, std::string_view key, bool& out) {
  if (const Value* v = o.find(key))
    if (v->is_bool()) out = v->as_bool();
}
inline void take(const Value& o, std::string_view key, std::optional<double>& out) {
  if (const Value* v = o.find(key)) out = v->is_number() ? std::optional<double>(v->as_number()) : std::nullopt;
}
inline Vec3 vec3(const Value& v) { return {v[std::size_t{0}].as_number(), v[1].as_number(), v[2].as_number()}; }
inline inline void take_rail(const Value& o, RailOptions& r, bool* given) {
  if (const Value* keys = o.find("keys")) {
    r.keys.clear();
    if (given) *given = true;
    for (const Value& k : keys->as_array()) {
      RailKey key;
      key.at = k["at"].as_number();
      key.eye = vec3(k["eye"]);
      if (const Value* t = k.find("target"); t && !t->is_null()) key.target = vec3(*t);
      if (const Value* f = k.find("fov"); f && f->is_number()) key.fov = f->as_number();
      r.keys.push_back(std::move(key));
    }
  }
  take(o, "loop", r.loop);
  take(o, "speed", r.speed);
  take(o, "period", r.period);
  if (const Value* n = o.find("name"); n && n->is_string()) r.name = n->as_string();
}

inline CameraOptions camera_options_from(const Value& o) {
  CameraOptions c;
  if (const Value* v = o.find("mode"); v && v->is_string()) c.mode = v->as_string();
  take(o, "width", c.width);
  take(o, "height", c.height);
  take(o, "fov", c.fov);
  take(o, "blend", c.blend);
  take(o, "fovKick", c.fov_kick);
  if (const Value* v = o.find("kickSpeeds")) c.kick_speeds = {(*v)[std::size_t{0}].as_number(), (*v)[1].as_number()};
  take(o, "hideWithin", c.hide_within);
  if (const Value* v = o.find("shake")) {
    take(*v, "max", c.shake.max);
    take(*v, "decay", c.shake.decay);
  }
  if (const Value* v = o.find("orbit")) {
    OrbitOptions& r = c.orbit;
    take(*v, "distance", r.distance);
    take(*v, "above", r.above);
    take(*v, "shoulder", r.shoulder);
    take(*v, "pitch", r.pitch);
    take(*v, "minPitch", r.min_pitch);
    take(*v, "maxPitch", r.max_pitch);
    take(*v, "follow", r.follow);
    take(*v, "followY", r.follow_y);
    take(*v, "recover", r.recover);
    take(*v, "radius", r.radius);
    take(*v, "recenter", r.recenter);
    take(*v, "recenterRate", r.recenter_rate);
  }
  if (const Value* v = o.find("chase")) {
    ChaseOptions& r = c.chase;
    take(*v, "distance", r.distance);
    take(*v, "height", r.height);
    take(*v, "rise", r.rise);
    take(*v, "lookHeight", r.look_height);
    take(*v, "lookAhead", r.look_ahead);
    take(*v, "lead", r.lead);
    take(*v, "turn", r.turn);
    take(*v, "turnBySpeed", r.turn_by_speed);
    take(*v, "swing", r.swing);
    take(*v, "swingRate", r.swing_rate);
    take(*v, "eyeRate", r.eye_rate);
    take(*v, "lookRate", r.look_rate);
    take(*v, "recover", r.recover);
    take(*v, "radius", r.radius);
    take(*v, "above", r.above);
    take(*v, "unblock", r.unblock);
  }
  if (const Value* v = o.find("first")) {
    take(*v, "eyeHeight", c.first.eye_height);
    take(*v, "minPitch", c.first.min_pitch);
    take(*v, "maxPitch", c.first.max_pitch);
  }
  if (const Value* v = o.find("frame")) {
    FrameOptions& r = c.frame;
    take(*v, "turn", r.turn);
    take(*v, "elevation", r.elevation);
    take(*v, "spin", r.spin);
    take(*v, "rate", r.rate);
    take(*v, "fill", r.fill);
    take(*v, "pixels", r.pixels);
    if (const Value* f = v->find("front")) {
      if (f->is_number()) r.front = f->as_number();
      else if (f->is_array()) r.front = vec3(*f);
      else r.front = std::monostate{};
    }
    take(*v, "collide", r.collide);
    take(*v, "radius", r.radius);
  }
  if (const Value* v = o.find("rail")) take_rail(*v, c.rail, nullptr);
  if (const Value* v = o.find("fixed")) {
    take_rail(*v, c.fixed.rest, &c.fixed.keys_given);
    if (const Value* e = v->find("eye"); e && !e->is_null()) c.fixed.eye = vec3(*e);
    if (const Value* t = v->find("target"); t && !t->is_null()) c.fixed.target = vec3(*t);
    take(*v, "fov", c.fixed.fov);
  }
  return c;
}


inline Value vec_json(const std::optional<Vec3>& v) {
  if (!v) return nullptr;
  return Value(json::Array{(*v)[0], (*v)[1], (*v)[2]});
}
inline Value num_json(const std::optional<double>& v) { return v ? Value(*v) : Value(nullptr); }
inline std::optional<Vec3> json_vec(const Value& v) {
  if (v.is_null()) return std::nullopt;
  return vec3(v);
}
inline std::optional<double> json_num(const Value& v) { return v.is_null() ? std::nullopt : std::optional<double>(v.as_number()); }

/** Camera.save(): the TypeScript's keys in its order. */
inline Value camera_state_json(const CameraState& s) {
  json::Object rigs;
  for (const auto& [name, r] : s.rigs) {
    if (const auto* o = std::get_if<OrbitState>(&r)) rigs.emplace_back(name, Value(json::Object{{"yaw", o->yaw}, {"pitch", o->pitch}, {"pivot", vec_json(o->pivot)}, {"arm", num_json(o->arm)}, {"armVel", o->arm_vel}, {"idle", o->idle}}));
    else if (const auto* c = std::get_if<ChaseState>(&r)) rigs.emplace_back(name, Value(json::Object{{"yaw", c->yaw}, {"side", Value(json::Array{c->side[0], c->side[1]})}, {"eye", vec_json(c->eye)}, {"look", vec_json(c->look)}, {"arm", num_json(c->arm)}, {"armVel", c->arm_vel}, {"reach", c->reach}}));
    else if (const auto* f = std::get_if<FirstState>(&r)) rigs.emplace_back(name, Value(json::Object{{"yaw", f->yaw}, {"pitch", f->pitch}}));
    else if (const auto* m = std::get_if<FrameState>(&r)) rigs.emplace_back(name, Value(json::Object{{"turn", m->turn}, {"eye", vec_json(m->eye)}, {"target", vec_json(m->target)}}));
    else if (const auto* t = std::get_if<RailState>(&r)) rigs.emplace_back(name, Value(json::Object{{"t", t->t}}));
    else if (const auto* b = std::get_if<std::vector<std::uint8_t>>(&r)) {
      json::Array bytes;
      for (const std::uint8_t x : *b) bytes.emplace_back(static_cast<double>(x));
      rigs.emplace_back(name, Value(std::move(bytes)));
    }
  }
  Value blend = nullptr;
  if (s.blending) blend = Value(json::Object{{"from", Value(json::Object{{"eye", vec_json(s.blending->from.eye)}, {"target", vec_json(s.blending->from.target)}, {"fov", s.blending->from.fov}})}, {"t", s.blending->t}, {"dur", s.blending->dur}});
  return Value(json::Object{{"schema", "keel-camera@1"}, {"eye", vec_json(s.eye)}, {"target", vec_json(s.target)}, {"fov", s.fov}, {"yaw", s.yaw}, {"pitch", s.pitch},
                            {"mode", s.mode}, {"width", s.width}, {"height", s.height}, {"time", s.time}, {"trauma", s.trauma}, {"nod", s.nod}, {"nodVel", s.nod_vel},
                            {"nearSubject", num_json(s.near_subject)}, {"entering", s.entering}, {"fresh", s.fresh}, {"blending", std::move(blend)}, {"kick", s.kick}, {"rigs", Value(std::move(rigs))}});
}

/** Camera.load()'s reading of it. `current` says which kind of rig each name is: its save() gives the shape. */
inline CameraState camera_state_of(const Value& st, const Camera& current) {
  const Value* schema = st.find("schema");
  if (!schema || !schema->is_string() || schema->as_string() != "keel-camera@1") throw std::invalid_argument("Not a saved camera (keel-camera@1).");
  CameraState s;
  s.eye = vec3(st["eye"]);
  s.target = vec3(st["target"]);
  s.fov = st["fov"].as_number();
  s.yaw = st["yaw"].as_number();
  s.pitch = st["pitch"].as_number();
  s.mode = st["mode"].as_string();
  s.width = st["width"].as_number();
  s.height = st["height"].as_number();
  s.time = st["time"].as_number();
  s.trauma = st["trauma"].as_number();
  s.nod = st["nod"].as_number();
  s.nod_vel = st["nodVel"].as_number();
  s.near_subject = json_num(st["nearSubject"]);
  s.entering = st["entering"].as_bool();
  s.fresh = st["fresh"].as_bool();
  if (const Value& b = st["blending"]; !b.is_null()) s.blending = Blend{View{vec3(b["from"]["eye"]), vec3(b["from"]["target"]), b["from"]["fov"].as_number()}, b["t"].as_number(), b["dur"].as_number()};
  s.kick = st["kick"].as_number();
  for (const auto& [name, v] : st["rigs"].as_object())
    for (const auto& r : current.rigs()) {
      if (r.first != name) continue;
      const RigState shape = r.second->save();
      if (std::holds_alternative<OrbitState>(shape)) s.rigs.emplace_back(name, OrbitState{v["yaw"].as_number(), v["pitch"].as_number(), json_vec(v["pivot"]), json_num(v["arm"]), v["armVel"].as_number(), v["idle"].as_number()});
      else if (std::holds_alternative<ChaseState>(shape)) s.rigs.emplace_back(name, ChaseState{v["yaw"].as_number(), {v["side"][std::size_t{0}].as_number(), v["side"][1].as_number()}, json_vec(v["eye"]), json_vec(v["look"]), json_num(v["arm"]), v["armVel"].as_number(), v["reach"].as_number()});
      else if (std::holds_alternative<FirstState>(shape)) s.rigs.emplace_back(name, FirstState{v["yaw"].as_number(), v["pitch"].as_number()});
      else if (std::holds_alternative<FrameState>(shape)) s.rigs.emplace_back(name, FrameState{v["turn"].as_number(), json_vec(v["eye"]), json_vec(v["target"])});
      else if (std::holds_alternative<RailState>(shape)) s.rigs.emplace_back(name, RailState{v["t"].as_number()});
      else if (std::holds_alternative<std::vector<std::uint8_t>>(shape)) {
        std::vector<std::uint8_t> bytes;
        for (const Value& x : v.as_array()) bytes.push_back(static_cast<std::uint8_t>(x.as_number()));
        s.rigs.emplace_back(name, std::move(bytes));
      }
    }
  return s;
}

}  // namespace keel::camera
