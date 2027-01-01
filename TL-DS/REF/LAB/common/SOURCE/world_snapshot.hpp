// GRAND-CONVERGENCE-HAIKU-1 . 07_WORLD . SOURCE/world_snapshot.hpp
// Canonical world state, digest, v1->v2 idempotent migration, replay.
#pragma once
#include "world_core.hpp"
#include <map>

namespace w7 {

struct WorldObject {
    u64 id = 0;
    int region = 0;
    i64 x = 0, y = 0;
    int kind = 0;
    i64 qty = 0;
};

struct LedgerEvent {
    u64 id = 0;         // unique event id
    i64 tick = 0;       // day/time at which it happens
    u64 cause = 0;      // 0 = root cause, otherwise id of a prior event
    std::string type;   // "spawn" | "transfer" | "harvest" | "tick"
    int region = 0;
    u64 obj = 0;
    i64 amount = 0;
};

struct WorldState {
    int version = 1;
    i64 tick = 0;
    u64 seed = 0;
    std::map<u64, WorldObject> objects;
    std::map<std::string, i64> resources;
    std::vector<LedgerEvent> events;
    std::map<u64, i64> replay_ticks; // event id -> applied tick (watermark)
};

inline std::string canonical_object(const WorldObject& o) {
    return "obj(" + u64s(o.id) + "," + std::to_string(o.region) + "," + i64s(o.x) + "," + i64s(o.y) + "," +
           std::to_string(o.kind) + "," + i64s(o.qty) + ")";
}

// Canonical text serialization: sorted keys, fixed field order, no whitespace.
inline std::string canonical_state(const WorldState& s) {
    std::string o = "W7|v" + std::to_string(s.version) + "|t" + i64s(s.tick) + "|s" + u64s(s.seed) + "|";
    o += "R[";
    for (const auto& kv : s.resources) {
        o += kv.first + "=" + i64s(kv.second) + ",";
    }
    o += "]|O[";
    for (const auto& kv : s.objects) o += canonical_object(kv.second) + ",";
    o += "]|E[";
    for (const auto& e : s.events) {
        o += "e(" + u64s(e.id) + "," + i64s(e.tick) + "," + u64s(e.cause) + "," + e.type + "," +
             std::to_string(e.region) + "," + u64s(e.obj) + "," + i64s(e.amount) + "),";
    }
    o += "]|W[";
    for (const auto& kv : s.replay_ticks) o += u64s(kv.first) + "=" + i64s(kv.second) + ",";
    o += "]";
    return o;
}

inline u64 state_digest(const WorldState& s) { return hash64(canonical_state(s), s.seed); }

// v1 -> v2 migration: adds the replay watermark map (derived from events) and
// canonicalizes resources. Idempotent: applying to an already-v2 state returns
// byte-identical canonical text.
inline WorldState migrate(WorldState s) {
    if (s.version < 2) {
        // v1 stored events without watermark; derive it deterministically.
        s.replay_ticks.clear();
        for (const auto& e : s.events) {
            auto it = s.replay_ticks.find(e.id);
            if (it == s.replay_ticks.end() || e.tick < it->second) s.replay_ticks[e.id] = e.tick;
        }
        s.version = 2;
    } else {
        // Already v2: still ensure deterministic watermark (no-op if consistent).
        for (const auto& e : s.events) {
            auto it = s.replay_ticks.find(e.id);
            if (it == s.replay_ticks.end()) s.replay_ticks[e.id] = e.tick;
        }
    }
    return s;
}

// Event application used by both replay and live stepping. Applies to the
// state deterministically; resource amounts clamp at zero with a deficit flag
// recorded in resources["deficit"].
inline bool apply_event(WorldState& s, const LedgerEvent& e, std::string* why = nullptr) {
    if (s.replay_ticks.count(e.id)) { if (why) *why = "DUPLICATE"; return false; }
    if (e.cause != 0) {
        auto it = s.replay_ticks.find(e.cause);
        if (it == s.replay_ticks.end()) { if (why) *why = "UNKNOWN_CAUSE"; return false; }
        if (it->second > e.tick) { if (why) *why = "FUTURE_CAUSE"; return false; }
    }
    if (e.type == "spawn") {
        WorldObject o; o.id = e.obj; o.region = e.region; o.qty = e.amount; o.kind = 0;
        if (s.objects.count(o.id)) { if (why) *why = "DUPLICATE_OBJECT"; return false; }
        s.objects[o.id] = o;
    } else if (e.type == "harvest") {
        auto it = s.objects.find(e.obj);
        if (it == s.objects.end()) { if (why) *why = "MISSING_OBJECT"; return false; }
        i64 take = e.amount;
        if (take > it->second.qty) { s.resources["deficit"] += (take - it->second.qty); take = it->second.qty; }
        it->second.qty -= take;
        s.resources["biomass"] += take;
    } else if (e.type == "transfer") {
        auto it = s.objects.find(e.obj);
        if (it == s.objects.end()) { if (why) *why = "MISSING_OBJECT"; return false; }
        it->second.region = e.region;
    } else if (e.type == "tick") {
        s.tick = e.tick;
    } else {
        if (why) *why = "UNKNOWN_TYPE";
        return false;
    }
    s.replay_ticks[e.id] = e.tick;
    s.events.push_back(e);
    if (e.tick > s.tick) s.tick = e.tick;
    return true;
}

// Replay from tick 0 with events sorted by (tick, id). Returns final state.
inline WorldState replay(WorldState base, std::vector<LedgerEvent> evs) {
    base.events.clear();
    base.replay_ticks.clear();
    base.version = 2;
    base.tick = 0;
    std::sort(evs.begin(), evs.end(), [](const LedgerEvent& a, const LedgerEvent& b) {
        if (a.tick != b.tick) return a.tick < b.tick;
        return a.id < b.id;
    });
    for (const auto& e : evs) {
        if (!apply_event(base, e)) {
            // Duplicate/invalid events are ignored in replay (idempotent logs).
            continue;
        }
        if (e.tick > base.tick) base.tick = e.tick;
    }
    return base;
}

} // namespace w7
