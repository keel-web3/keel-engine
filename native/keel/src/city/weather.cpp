// packages/city/src/weather.ts, plows.ts. A pure function of the city and the game clock. The TS keeps a table of skies: this works each
// one out, so a Weather has no state to share between threads.
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <string>

#include "keel/city.hpp"
#include "keel/hash.hpp"
#include "keel/noise.hpp"
#include "shared.hpp"

namespace keel {
using namespace city_detail;

namespace {

struct ClimateSpec {
  double mean, seasonal, daily, wet[4], storms, heavy, fog, prevailing, breeze;
};
const ClimateSpec& spec_of(Climate c) {
  // In Climate's order.
  static const ClimateSpec kSpecs[] = {
      {11, 11, 6, {0.4, 0.35, 0.45, 0.45}, 0.3, 22, 0.3, 1.6, 5},
      {3, 16, 6, {0.35, 0.4, 0.45, 0.45}, 0.2, 14, 0.25, 1.9, 6},
      {23, 5, 5, {0.25, 0.45, 0.3, 0.15}, 0.55, 40, 0.15, 1.2, 5},
      {17, 8, 7, {0.25, 0.05, 0.3, 0.45}, 0.2, 20, 0.2, 0.6, 4},
      {22, 9, 12, {0.08, 0.1, 0.06, 0.1}, 0.6, 30, 0.02, 2.4, 7},
  };
  return kSpecs[static_cast<int>(c)];
}

double wander(double seed, double minute, double span) {
  const double k = std::floor(minute / span), t = smooth(0, 1, (minute - k * span) / span);
  const double a = hash2(k, 0, to_int32(seed)), b = hash2(k + 1, 0, to_int32(seed));
  return a + (b - a) * t;
}
double patch(double seed, double x, double z, double span) {
  const double fx = x / span, fz = z / span, ix = std::floor(fx), iz = std::floor(fz), tx = smooth(0, 1, fx - ix), tz = smooth(0, 1, fz - iz);
  const int s = to_int32(seed);
  const double a = hash2(ix, iz, s), b = hash2(ix + 1, iz, s), c = hash2(ix, iz + 1, s), d = hash2(ix + 1, iz + 1, s);
  return a + (b - a) * tx + (c - a) * tz + (a - b - c + d) * tx * tz;
}

constexpr double kShowerDrift = 6, kSaltMinutes = 240, kMemory = 7 * kMinutesPerDay, kStep = 30;

}  // namespace

std::string_view name_of(Season s) {
  static constexpr std::string_view kNames[] = {"spring", "summer", "autumn", "winter"};
  return kNames[static_cast<int>(s)];
}
std::string_view name_of(CloudKind k) {
  static constexpr std::string_view kNames[] = {"clear", "cirrus", "cumulus", "stratus", "nimbostratus", "storm", "fog"};
  return kNames[static_cast<int>(k)];
}
std::string_view name_of(Intensity k) {
  static constexpr std::string_view kNames[] = {"none", "light", "medium", "heavy"};
  return kNames[static_cast<int>(k)];
}
std::string_view name_of(Precip k) {
  static constexpr std::string_view kNames[] = {"none", "rain", "sleet", "snow"};
  return kNames[static_cast<int>(k)];
}
std::string_view name_of(RoadSurface k) {
  static constexpr std::string_view kNames[] = {"dry", "wet", "snow", "ice"};
  return kNames[static_cast<int>(k)];
}

Calendar calendar_at(double minute) {
  const double day = std::floor(minute / kMinutesPerDay), minute_of_day = minute - day * kMinutesPerDay;
  const double year = std::floor(day / kDaysPerYear), day_of_year = day - year * kDaysPerYear;
  const double s = std::floor(day_of_year / 90);
  Calendar c;
  c.minute = minute;
  c.year = year + 1;
  c.day_of_year = day_of_year;
  c.minute_of_day = minute_of_day;
  c.season = static_cast<Season>(static_cast<int>(s));
  c.year_phase = day_of_year / kDaysPerYear;
  c.season_phase = (day_of_year - s * 90) / 90;
  c.sun = -dcos((minute_of_day / kMinutesPerDay) * kPi * 2);
  return c;
}

Weather::Weather(const CitySite& site) : climate_(climate_of(site)) {
  const std::string text = site.cell ? "weather|world|" + site.cell->world : "weather|" + site.seed;
  seed_ = fnv1a32_signed(text);
  if (site.cell) {
    ox_ = site.cell->x * site.size;
    oz_ = site.cell->z * site.size;
  }
}

Sky Weather::sky(double minute) const {
  const ClimateSpec& C = spec_of(climate_);
  const double seed = seed_;
  const Calendar cal = calendar_at(minute);
  const int s = static_cast<int>(cal.season);
  const double next = C.wet[(s + 1) % 4], wet_odds = C.wet[s] + (next - C.wet[s]) * smooth(0, 1, sat((cal.season_phase - 0.75) / 0.25));
  const double front = wander(seed, minute, 1440) * 0.7 + wander(seed + 1, minute, 300) * 0.3;
  const double threshold = 1 - wet_odds;
  const double wet = sat((front - threshold) / js::max(0.05, 1 - threshold));
  const bool warm = s == 1 || (s == 0 && cal.season_phase > 0.6);
  const double storm = warm && wet > 0.35 && wander(seed + 2, minute, 720) < C.storms ? sat((wet - 0.35) / 0.4) * sat(0.4 + cal.sun) : 0;
  const double rate = wet > 0.05 ? C.heavy * (wet * wet * 0.55 + storm * 0.45) : 0;
  const double cover = sat(0.15 + 0.2 * wander(seed + 3, minute, 480) + front * 0.6 + wet * 0.5);
  const double seasonal = dcos(((cal.day_of_year - 135) / kDaysPerYear) * kPi * 2) * C.seasonal;
  const double daily = dcos(((cal.minute_of_day - 900) / kMinutesPerDay) * kPi * 2) * C.daily * (1 - 0.6 * cover);
  const double temp = C.mean + seasonal + daily + (wander(seed + 4, minute, 2880) - 0.5) * 8 - wet * 3 - storm * 4;
  const double wind_dir = C.prevailing + (wander(seed + 5, minute, 1440) - 0.5) * 2.4 + (wander(seed + 6, minute, 180) - 0.5) * 0.5;
  const double wind = C.breeze * (0.4 + 0.9 * wander(seed + 7, minute, 360)) + wet * 5 + storm * 9;
  const double gust = wind * (1.2 + 0.5 * wander(seed + 8, minute, 20)) + storm * 8;
  const double dawn = sat(1 - std::fabs(cal.minute_of_day - 360) / 180);
  const double fog = wander(seed + 9, std::floor(minute / 1440) * 1440, 1440) < C.fog ? dawn * sat(1 - wind / 6) * sat(1 - wet * 2) : 0;
  const CloudKind kind = fog > 0.4 ? CloudKind::fog : storm > 0.2 ? CloudKind::storm : wet > 0.35 ? CloudKind::nimbostratus : wet > 0.05 || cover > 0.75 ? CloudKind::stratus : cover > 0.4 ? CloudKind::cumulus : cover > 0.22 ? CloudKind::cirrus : CloudKind::clear;
  const double lightning = storm > 0.3 ? storm * storm * 6 : 0;
  Sky out;
  out.minute = minute;
  out.cover = cover;
  out.kind = kind;
  out.rate = rate;
  out.wind_dir = wind_dir;
  out.wind = wind;
  out.gust = gust;
  out.lightning = lightning;
  out.fog = fog;
  out.temp = temp;
  return out;
}

AirNow Weather::now(double x, double z, double altitude, double minute) const {
  const ClimateSpec& C = spec_of(climate_);
  const double seed = seed_;
  const Sky S = sky(minute);
  const double drift = kShowerDrift * C.breeze * minute;
  const double px = x + ox_ - dsin(C.prevailing) * drift, pz = z + oz_ - dcos(C.prevailing) * drift;
  const double local = S.rate > 0 ? S.rate * sat(0.35 + 1.1 * patch(seed + 10, px, pz, 3500) + (S.kind == CloudKind::storm ? 0.6 * patch(seed + 11, px, pz, 1200) - 0.3 : 0)) : 0;
  AirNow out;
  out.temp = S.temp - 0.0065 * js::max(0, altitude);
  out.precip = local < 0.05 ? Precip::none : out.temp < 0.5 ? Precip::snow : out.temp < 2.5 ? Precip::sleet : Precip::rain;
  out.intensity = local < 0.05 ? Intensity::none : local < 2.5 ? Intensity::light : local < 8 ? Intensity::medium : Intensity::heavy;
  out.rate = local;
  return out;
}

Here Weather::plowed(double x, double z, double altitude, double minute, std::span<const double> passes) const {
  double water = 0, snow = 0, salted = -kInf;
  std::size_t pass = 0;
  const double end = std::floor(minute / kStep) * kStep;
  for (double m = end - kMemory; m <= end; m += kStep) {
    while (pass < passes.size() && passes[pass] <= m) {
      if (passes[pass] > m - kStep) {
        snow *= 0.1;
        salted = passes[pass];
      }
      pass += 1;
    }
    const Sky S = sky(m);
    const AirNow n = now(x, z, altitude, m);
    const double h = kStep / 60;
    const double sun_up = sat(calendar_at(m).sun * 1.5) * (1 - S.cover * 0.7);
    if (n.precip == Precip::snow) {
      snow += n.rate * 10 * h;
    } else if (n.precip == Precip::sleet) {
      snow += n.rate * 4 * h;
      water += n.rate * 0.5 * h;
    } else if (n.precip == Precip::rain) {
      water += n.rate * h;
    }
    if (snow > 0 && n.temp > 0) {
      const double melt = js::min(snow, (n.temp * 1.8 + sun_up * 4 + (n.precip == Precip::rain ? n.rate * 3 : 0)) * h);
      snow -= melt;
      water += melt * 0.02;
    }
    snow = js::min(900, snow * (1 - 0.004 * h));
    water = js::min(3, water);
    const double dry = (0.12 + S.wind * 0.02 + sun_up * 0.35 + js::max(0, n.temp) * 0.02) * h;
    water = js::max(0, water - (n.precip == Precip::none ? dry : dry * 0.15));
  }
  const AirNow n = now(x, z, altitude, minute);
  const bool salt = minute - salted < kSaltMinutes && n.temp > -9;
  Here out;
  out.air = n;
  out.water = water;
  out.ice = water > 0.3 && n.temp < -0.5 && !salt;
  out.snow = snow;
  return out;
}

RoadSurface Weather::surface_at(double x, double z, double altitude, double minute) const { return road_surface_of(at(x, z, altitude, minute)); }

RoadSurface road_surface_of(const Here& h) {
  const double road = h.snow * kRoadSnow;
  if (h.ice || (road > 8 && h.air.temp < -3)) return RoadSurface::ice;
  if (road > 12 || (h.air.precip == Precip::snow && h.air.intensity == Intensity::heavy)) return RoadSurface::snow;
  if (h.water > 0.25 || h.air.precip == Precip::rain || h.air.precip == Precip::sleet || road > 2) return RoadSurface::wet;
  return RoadSurface::dry;
}

// ---- plows.ts

namespace {

constexpr double kFast = 11, kSlow = 8, kCallOut = 4;
constexpr double kPriority[] = {6, 4, 2, 0, 4, 6};  // RoadClass's order
double priority(RoadClass c) { return kPriority[static_cast<int>(c)]; }

}  // namespace

Plows::Plows(std::shared_ptr<const City> city) : city_(std::move(city)), weather_(city_->site()) {
  const RoadGraph& g = city_->graph();
  const Draws D(city_->site().seed, "plows");
  double total = 0;
  for (const RoadEdge& e : g.edges) {
    if (e.cls != RoadClass::alley && e.path->length > 1) total += e.path->length;
  }
  const double km = total / 1000;
  fleet_ = static_cast<int>(js::max(2, js::min(10, 2 + js_round(km / 6))));
  std::set<int> ring;
  for (const RoadEdge& e : g.edges) {
    if (e.cls == RoadClass::highway) {
      ring.insert(e.a);
      ring.insert(e.b);
    }
  }
  const std::vector<int> nodes(ring.begin(), ring.end());
  const double count = static_cast<double>(nodes.size());
  for (int i = 0; i < fleet_; ++i) {
    depots_.push_back(!nodes.empty() ? nodes[static_cast<std::size_t>(std::fmod(std::floor(((i + D.u("depot")) / fleet_) * count), count))] : g.nodes[0].id);
  }
}

std::optional<double> Plows::call_out(double shift) const {
  const auto hit = callouts_.find(shift);
  if (hit != callouts_.end()) return hit->second;
  std::optional<double> when;
  for (double m = shift * kPlowShift; m < (shift + 1) * kPlowShift; m += 30) {
    if (weather_.at(0, 0, 0, m).snow * kRoadSnow > kCallOut) {
      when = m;
      break;
    }
  }
  callouts_[shift] = when;
  return when;
}

const Plows::Shift& Plows::drive(double shift) const {
  const std::lock_guard<std::mutex> guard(lock_);
  const auto hit = shifts_.find(shift);
  if (hit != shifts_.end()) return hit->second;
  const RoadGraph& g = city_->graph();
  std::map<int, int> index;
  for (std::size_t i = 0; i < g.nodes.size(); ++i) index[g.nodes[i].id] = static_cast<int>(i);
  Shift out;
  const auto start = call_out(shift);
  if (start) {
    const double end = (shift + 1) * kPlowShift;
    std::map<int, int> visits;
    struct Plow {
      int node;
      double t;
      int last = -1, step = 0;
      bool done = false;
    };
    std::vector<Plow> now;
    for (int p = 0; p < fleet_; ++p) now.push_back({depots_[idx(p)], *start + p * 2});
    for (int guard_n = 0; guard_n < fleet_ * 4000; ++guard_n) {
      int p = -1;
      for (int i = 0; i < fleet_; ++i) {
        const Plow& q = now[idx(i)];
        if (!q.done && q.t < end && (p < 0 || q.t < now[idx(p)].t)) p = i;
      }
      if (p < 0) break;
      Plow& q = now[idx(p)];
      int best = -1;
      double best_score = -kInf;
      for (const int id : g.at[idx(index.at(q.node))]) {
        const RoadEdge& e = g.edges[idx(id)];
        if (e.cls == RoadClass::alley || e.path->length < 2) continue;
        if (e.one_way && e.a != q.node) continue;
        const auto v = visits.find(id);
        const double seen = v != visits.end() ? v->second : 0;
        const double score = priority(e.cls) * (seen == 0 ? 3 : 1 / (1 + seen)) - (id == q.last ? 20 : 0) + hash2(shift * 131 + p, q.step * 977.0 + id, 0x5170) * 1.5;
        if (score > best_score) {
          best_score = score;
          best = id;
        }
      }
      if (best < 0) {
        q.done = true;
        continue;
      }
      const RoadEdge& e = g.edges[idx(best)];
      const bool fwd = e.a == q.node || e.a == e.b;
      const double speed = priority(e.cls) >= 4 ? kFast : kSlow;
      const double t1 = q.t + e.path->length / speed;
      const PlowLeg leg{p, best, fwd, q.t, t1};
      out.legs.push_back(leg);
      out.by_edge[best].push_back(leg);
      visits[best] += 1;
      q.node = fwd ? e.b : e.a;
      q.last = best;
      q.t = t1;
      q.step += 1;
    }
  }
  return shifts_.emplace(shift, std::move(out)).first->second;
}

std::vector<double> Plows::passes(int edge, double s, double minute) const {
  const double shift = std::floor(minute / kPlowShift);
  std::vector<double> out;
  for (double k = shift - 2; k <= shift; k += 1) {
    const Shift& sh = drive(k);
    const auto it = sh.by_edge.find(edge);
    if (it == sh.by_edge.end()) continue;
    for (const PlowLeg& leg : it->second) {
      const double len = city_->graph().edges[idx(edge)].path->length, f = js::max(0, js::min(1, (leg.fwd ? s : len - 1 - s) / js::max(1, len - 1)));
      const double t = leg.t0 + (leg.t1 - leg.t0) * f;
      if (t <= minute) out.push_back(t);
    }
  }
  std::sort(out.begin(), out.end());
  return out;
}

Here Plows::road(double x, double z, double altitude, double minute) const {
  const RoadGraph& g = city_->graph();
  const auto at = city_->plan->net->field->at(x, z);
  if (at && std::fabs(at->d) <= std::fabs(at->half) + 0.5 && g.edges[idx(at->edge)].cls != RoadClass::alley) return weather_.plowed(x, z, altitude, minute, passes(at->edge, at->s, minute));
  return weather_.at(x, z, altitude, minute);
}

std::vector<PlowAt> Plows::at(double minute) const {
  std::vector<PlowAt> out;
  std::set<int> seen;
  for (const PlowLeg& leg : drive(std::floor(minute / kPlowShift)).legs) {
    if (seen.count(leg.plow) || minute < leg.t0 || minute >= leg.t1) continue;
    seen.insert(leg.plow);
    const Path& p = *city_->graph().edges[idx(leg.edge)].path;
    const int L = p.length;
    const double f = (minute - leg.t0) / (leg.t1 - leg.t0), s = (leg.fwd ? f : 1 - f) * (L - 1);
    const int i = static_cast<int>(js::max(0, js::min(L - 2, std::floor(s))));
    const double u = s - i, x = p.x[idx(i)] + (p.x[idx(i + 1)] - p.x[idx(i)]) * u, z = p.z[idx(i)] + (p.z[idx(i + 1)] - p.z[idx(i)]) * u;
    out.push_back({leg.plow, leg.edge, s, leg.fwd, x, z, p.yaw[idx(i)] + (leg.fwd ? 0 : kPi)});
  }
  return out;
}

double Plows::cleared(int edge, double s, double x, double z, double altitude, double minute) const {
  const std::vector<double> ps = passes(edge, s, minute);
  double total = 0;
  for (std::size_t i = 0; i < ps.size(); ++i) total += weather_.plowed(x, z, altitude, ps[i] - 0.5, std::span(ps).first(i)).snow * kRoadSnow * 0.9;
  return total;
}

std::shared_ptr<const Plows> plows_for(const std::shared_ptr<const City>& city) {
  static std::mutex lock;
  static std::map<const City*, std::weak_ptr<const Plows>> held;
  const std::lock_guard<std::mutex> guard(lock);
  auto& slot = held[city.get()];
  if (auto hit = slot.lock()) return hit;
  auto made = std::make_shared<const Plows>(city);
  slot = made;
  return made;
}

}  // namespace keel
