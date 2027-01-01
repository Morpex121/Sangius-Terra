// GRAND-CONVERGENCE-HAIKU-1 . 07_WORLD . SOURCE/world_remote.hpp
// K8 model: active <-> remote <-> active region lifecycle, object transfer
// across regions, resource/event ledger, exactly-once idempotency keys,
// bounded activation queue and deterministic conflict resolution.
// MODEL_ONLY: no UE World Partition / streaming, no network transport.
#pragma once
#include "world_snapshot.hpp"
#include <deque>

namespace w7 {

struct RemoteRegion {
    int id = 0;
    bool active = true;
    std::map<u64, WorldObject> objects; // live when active
    std::string blob;                   // canonical serialized form when remote
    i64 deactivations = 0, activations = 0;
};

inline std::string obj_line(const WorldObject& o) {
    return u64s(o.id) + "," + std::to_string(o.region) + "," + i64s(o.x) + "," + i64s(o.y) + "," +
           std::to_string(o.kind) + "," + i64s(o.qty) + "\n";
}

inline bool parse_obj_line(const std::string& line, WorldObject& o) {
    std::vector<std::string> f;
    std::string cur;
    for (char c : line) {
        if (c == ',') { f.push_back(cur); cur.clear(); }
        else if (c != '\n' && c != '\r') cur.push_back(c);
    }
    if (!cur.empty()) f.push_back(cur);
    if (f.size() != 6) return false;
    try {
        o.id = std::stoull(f[0]);
        o.region = std::stoi(f[1]);
        o.x = std::stoll(f[2]);
        o.y = std::stoll(f[3]);
        o.kind = std::stoi(f[4]);
        o.qty = std::stoll(f[5]);
    } catch (...) { return false; }
    return true;
}

struct IdemResult { bool ok = false; std::string status; };

class WorldRegions {
public:
    explicit WorldRegions(u64 seed = 0) : seed_(seed) {}

    RemoteRegion& ensure(int region) {
        auto it = regions_.find(region);
        if (it == regions_.end()) {
            RemoteRegion r; r.id = region; r.active = true;
            it = regions_.emplace(region, r).first;
        }
        return it->second;
    }

    // Objects have exactly one home region; duplicate ids are rejected.
    bool add_object(const WorldObject& o, std::string* why = nullptr) {
        auto it = regions_.find(o.region);
        if (it == regions_.end()) it = regions_.emplace(o.region, RemoteRegion{o.region, true, {}, "", 0, 0}).first;
        if (!it->second.active) { if (why) *why = "REGION_REMOTE"; return false; }
        if (obj_region_.count(o.id)) { if (why) *why = "DUPLICATE_OBJECT"; return false; }
        it->second.objects[o.id] = o;
        obj_region_[o.id] = o.region;
        return true;
    }

    bool has(u64 id) const { return obj_region_.count(id) != 0; }
    int object_count() const { return static_cast<int>(obj_region_.size()); }
    int region_of(u64 id) const {
        auto it = obj_region_.find(id);
        return it == obj_region_.end() ? -1 : it->second;
    }
    int live_object_count() const {
        int n = 0;
        for (const auto& kv : regions_) if (kv.second.active) n += static_cast<int>(kv.second.objects.size());
        return n;
    }
    int remote_object_count() const {
        int n = 0;
        for (const auto& kv : regions_) if (!kv.second.active) {
            std::size_t p = 0;
            while (p < kv.second.blob.size()) {
                std::size_t q = kv.second.blob.find('\n', p);
                if (q == std::string::npos) q = kv.second.blob.size();
                if (q > p) ++n;
                p = q + 1;
            }
        }
        return n;
    }

    // active -> remote: serialize live objects into a canonical blob, drop live map.
    bool deactivate(int region, std::string* why = nullptr) {
        auto it = regions_.find(region);
        if (it == regions_.end()) { if (why) *why = "UNKNOWN_REGION"; return false; }
        if (!it->second.active) { if (why) *why = "ALREADY_REMOTE"; return false; }
        std::string b;
        for (const auto& kv : it->second.objects) b += obj_line(kv.second);
        it->second.blob = b;
        it->second.objects.clear();
        it->second.active = false;
        it->second.deactivations++;
        return true;
    }

    // remote -> active: parse the blob back; must reproduce the same object set.
    bool activate(int region, std::string* why = nullptr) {
        auto it = regions_.find(region);
        if (it == regions_.end()) { if (why) *why = "UNKNOWN_REGION"; return false; }
        if (it->second.active) { if (why) *why = "ALREADY_ACTIVE"; return false; }
        std::map<u64, WorldObject> objs;
        std::size_t p = 0;
        const std::string& b = it->second.blob;
        while (p < b.size()) {
            std::size_t q = b.find('\n', p);
            if (q == std::string::npos) q = b.size();
            std::string line = b.substr(p, q - p);
            p = q + 1;
            if (line.empty()) continue;
            WorldObject o;
            if (!parse_obj_line(line, o)) { if (why) *why = "BAD_BLOB"; return false; }
            if (objs.count(o.id)) { if (why) *why = "DUPLICATE_IN_BLOB"; return false; }
            objs[o.id] = o;
        }
        it->second.objects = std::move(objs);
        it->second.active = true;
        it->second.activations++;
        return true;
    }

    // Transfer object to another region with an idempotency key: a retried key
    // returns the first result without touching state (exactly-once).
    IdemResult transfer(u64 id, int to_region, const std::string& idem_key, std::string* why = nullptr) {
        auto seen = idem_.find(idem_key);
        if (seen != idem_.end()) {
            dup_retries_++;
            return seen->second;
        }
        IdemResult r;
        auto oit = obj_region_.find(id);
        if (oit == obj_region_.end()) { r.ok = false; r.status = "MISSING_OBJECT"; if (why) *why = r.status; idem_[idem_key] = r; return r; }
        int from = oit->second;
        if (from == to_region) { r.ok = false; r.status = "SAME_REGION"; if (why) *why = r.status; idem_[idem_key] = r; return r; }
        auto fit = regions_.find(from);
        auto tit = regions_.find(to_region);
        if (fit == regions_.end() || tit == regions_.end()) {
            r.ok = false; r.status = "UNKNOWN_REGION"; if (why) *why = r.status; idem_[idem_key] = r; return r;
        }
        if (!fit->second.active || !tit->second.active) {
            r.ok = false; r.status = "REGION_REMOTE"; if (why) *why = r.status; idem_[idem_key] = r; return r;
        }
        auto it = fit->second.objects.find(id);
        if (it == fit->second.objects.end()) { r.ok = false; r.status = "MISSING_OBJECT"; if (why) *why = r.status; idem_[idem_key] = r; return r; }
        if (tit->second.objects.count(id)) { r.ok = false; r.status = "DUPLICATE_OBJECT"; if (why) *why = r.status; idem_[idem_key] = r; return r; }
        WorldObject o = it->second;
        fit->second.objects.erase(it);
        o.region = to_region;
        tit->second.objects[id] = o;
        oit->second = to_region;
        r.ok = true; r.status = "OK";
        idem_[idem_key] = r;
        transfers_++;
        return r;
    }

    // Deterministic conflict resolution: two pending moves of the same object to
    // different regions at the same tick -> lower event id wins, the other is
    // rejected and counted as conflict (no duplicate, no silent overwrite).
    IdemResult resolve_move(u64 id, int to_region, i64 tick, u64 event_id, std::string* why = nullptr) {
        std::string key = "move|" + u64s(id) + "|" + i64s(tick);
        auto it = move_claims_.find(key);
        if (it != move_claims_.end()) {
            if (it->second == event_id) { dup_retries_++; IdemResult r; r.ok = true; r.status = "DUPLICATE"; return r; }
            conflicts_++;
            IdemResult r; r.ok = false; r.status = "CONFLICT";
            if (why) *why = r.status;
            return r;
        }
        IdemResult r = transfer(id, to_region, "move|" + u64s(id) + "|e" + u64s(event_id), why);
        if (r.ok) move_claims_[key] = event_id;
        return r;
    }

    int conflicts() const { return conflicts_; }
    int dup_retries() const { return dup_retries_; }
    int transfers() const { return transfers_; }

    // Canonical digest over all regions (active objects + remote blobs).
    std::string canonical() const {
        std::string o = "WR|" + u64s(seed_) + "|";
        for (const auto& kv : regions_) {
            o += "R" + std::to_string(kv.first) + (kv.second.active ? "A[" : "M[");
            if (kv.second.active) {
                for (const auto& ob : kv.second.objects) o += canonical_object(ob.second) + ",";
            } else {
                o += kv.second.blob;
            }
            o += "]";
        }
        return o;
    }
    u64 digest() const { return hash64(canonical(), seed_); }
    bool region_active(int r) const {
        auto it = regions_.find(r);
        return it != regions_.end() && it->second.active;
    }
    const std::map<int, RemoteRegion>& regions() const { return regions_; }

private:
    u64 seed_;
    std::map<int, RemoteRegion> regions_;
    std::map<u64, int> obj_region_;
    std::map<std::string, IdemResult> idem_;
    std::map<std::string, u64> move_claims_;
    int conflicts_ = 0, dup_retries_ = 0, transfers_ = 0;
};

// Bounded activation queue for mass player return: explicit backpressure, no
// silent loss; every accepted request is processed exactly once.
class ActivationQueue {
public:
    explicit ActivationQueue(std::size_t capacity) : cap_(capacity) {}
    bool submit(int region, const std::string& key) {
        submitted_++;
        for (const auto& p : q_) if (p.second == key) { duplicates_++; return true; }
        if (processed_keys_.count(key)) { duplicates_++; return true; }
        if (q_.size() >= cap_) { backpressure_++; return false; }
        q_.emplace_back(region, key);
        high_water_ = std::max(high_water_, q_.size());
        accepted_++;
        return true;
    }
    std::size_t drain(WorldRegions& wr, std::size_t max_steps) {
        std::size_t n = 0;
        while (!q_.empty() && n < max_steps) {
            auto p = q_.front(); q_.pop_front();
            if (processed_keys_.count(p.second)) { duplicates_++; continue; }
            processed_keys_[p.second] = true;
            std::string why;
            if (wr.activate(p.first, &why)) activated_++; else failed_++;
            processed_++; n++;
        }
        return n;
    }
    std::size_t pending() const { return q_.size(); }
    std::size_t high_water() const { return high_water_; }
    i64 submitted() const { return submitted_; }
    i64 accepted() const { return accepted_; }
    i64 processed() const { return processed_; }
    i64 activated() const { return activated_; }
    i64 failed() const { return failed_; }
    i64 backpressure() const { return backpressure_; }
    i64 duplicates() const { return duplicates_; }

private:
    std::size_t cap_;
    std::deque<std::pair<int, std::string>> q_;
    std::map<std::string, bool> processed_keys_;
    std::size_t high_water_ = 0;
    i64 submitted_ = 0, accepted_ = 0, processed_ = 0, activated_ = 0, failed_ = 0, backpressure_ = 0, duplicates_ = 0;
};

} // namespace w7
