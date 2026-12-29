#include "wms_envelope.h"
#include "wms_policy.h"

#include <algorithm>
#include <cmath>
#include <new>
#include <set>

namespace wms {
namespace {

bool Fail(ValidationResult& r, const std::string& code, const std::string& detail) {
    r.ok = false; r.code = code; r.detail = detail; return false;
}

bool IsSafeIdent(const std::string& s, size_t minlen, size_t maxlen, bool allow_slash) {
    if (s.size() < minlen || s.size() > maxlen) return false;
    if (allow_slash) return IsSafeIdentityNamespace(s, maxlen);
    return IsSafeLogicalBodyId(s, maxlen);
}
bool IsVersion(const std::string& s) {
    size_t dot = s.find('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 >= s.size()) return false;
    auto digits = [](size_t a, size_t b, const std::string& x) {
        for (size_t i = a; i < b; ++i) if (x[i] < '0' || x[i] > '9') return false;
        return true;
    };
    if (s.find('.', dot + 1) != std::string::npos) return false;
    return digits(0, dot, s) && digits(dot + 1, s.size(), s);
}
bool IsTxId(const std::string& s) {
    if (s.size() != 39) return false;
    if (s.compare(0, 3, "tx-") != 0) return false;
    for (size_t i = 3; i < s.size(); ++i) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || c == '-')) return false;
    }
    return s[11] == '-' && s[16] == '-' && s[21] == '-' && s[26] == '-';
}
bool IsHex64(const std::string& s) {
    if (s.size() != 64) return false;
    for (char c : s) if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'))) return false;
    return true;
}
bool IsInt(const JValue& v) { return v.type == JValue::Type::Number && v.number_is_int; }
bool IsNum(const JValue& v) { return v.type == JValue::Type::Number; }
bool IsStr(const JValue& v) { return v.type == JValue::Type::String; }
bool IsObj(const JValue& v) { return v.type == JValue::Type::Object; }
bool IsArr(const JValue& v) { return v.type == JValue::Type::Array; }

bool CheckKeys(const JValue& obj, const std::set<std::string>& allowed,
               const std::set<std::string>& required, const std::string& path, ValidationResult& r) {
    if (!IsObj(obj)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + " must be object");
    for (const auto& req : required) if (!obj.Find(req))
        return Fail(r, "SCHEMA_VALIDATION_ERROR", path + " missing required field " + req);
    for (const auto& kv : obj.obj) if (!allowed.count(kv.first))
        return Fail(r, "SCHEMA_VALIDATION_ERROR", path + " unknown field " + kv.first);
    return true;
}

bool CheckVec(const JValue& v, size_t n, const std::string& path, ValidationResult& r) {
    if (!IsArr(v) || v.arr.size() != n) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + " must be array of " + std::to_string(n) + " numbers");
    for (const auto& x : v.arr) if (!IsNum(x)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + " contains non-number");
    return true;
}
bool CheckPresenceNumber(const JValue& v, const std::string& path, ValidationResult& r) {
    if (!IsObj(v)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + " must be object");
    const JValue* status = v.Find("status");
    if (!status || !IsStr(*status)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".status missing/not string");
    if (status->str == "VALUE") {
        if (!CheckKeys(v, {"status", "value"}, {"status", "value"}, path, r)) return false;
        if (!IsNum(*v.Find("value"))) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".value must be number");
    } else {
        if (!CheckKeys(v, {"status", "reason_code"}, {"status", "reason_code"}, path, r)) return false;
        const std::string& st = status->str;
        if (st != "NOT_APPLICABLE" && st != "UNSUPPORTED" && st != "UNKNOWN" && st != "NOT_CAPTURED")
            return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".status unsupported value");
        const JValue* rc = v.Find("reason_code");
        if (!rc || !IsStr(*rc) || rc->str.empty() || rc->str.size() > 96)
            return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".reason_code invalid");
    }
    return true;
}
bool CheckPresenceMap(const JValue& v, const std::string& path, ValidationResult& r) {
    if (!IsObj(v)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + " must be object");
    const JValue* status = v.Find("status");
    if (!status || !IsStr(*status)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".status missing/not string");
    if (status->str == "VALUE") {
        if (!CheckKeys(v, {"status", "value"}, {"status", "value"}, path, r)) return false;
        const JValue* val = v.Find("value");
        if (!IsObj(*val)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".value must be object");
        for (const auto& kv : val->obj) {
            if (!IsNum(kv.second)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".value entry must be number");
        }
    } else {
        if (!CheckKeys(v, {"status", "reason_code"}, {"status", "reason_code"}, path, r)) return false;
        const std::string& st = status->str;
        if (st != "NOT_APPLICABLE" && st != "UNSUPPORTED" && st != "UNKNOWN" && st != "NOT_CAPTURED")
            return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".status unsupported value");
        const JValue* rc = v.Find("reason_code");
        if (!rc || !IsStr(*rc) || rc->str.empty() || rc->str.size() > 96)
            return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".reason_code invalid");
    }
    return true;
}

bool CheckState(const JValue& st, const std::string& path, ValidationResult& r) {
    if (!CheckKeys(st, {"stored_charge","humidity","temperature_k","surface_temperature_k","core_temperature_k","em_fields","magic_injection_j_by_source"},
                   {"stored_charge","humidity","temperature_k","surface_temperature_k","core_temperature_k","em_fields","magic_injection_j_by_source"}, path, r)) return false;
    if (!IsNum(*st.Find("stored_charge"))) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".stored_charge must number");
    if (!CheckPresenceNumber(*st.Find("humidity"), path + ".humidity", r)) return false;
    for (const char* k : {"temperature_k","surface_temperature_k","core_temperature_k"}) {
        const JValue* v = st.Find(k);
        if (!v || !IsNum(*v) || (v->number_is_int ? v->number_int < 0 : v->number_double < 0))
            return Fail(r, "SCHEMA_VALIDATION_ERROR", path + "." + k + " must be nonnegative number");
    }
    if (!CheckPresenceMap(*st.Find("em_fields"), path + ".em_fields", r)) return false;
    if (!CheckPresenceMap(*st.Find("magic_injection_j_by_source"), path + ".magic_injection_j_by_source", r)) return false;
    return true;
}

bool CheckPart(const JValue& p, const std::string& path, ValidationResult& r) {
    if (!CheckKeys(p, {"material_id","fill_fraction","vertices","indices","tri_slot"},
                   {"material_id","fill_fraction","vertices","indices","tri_slot"}, path, r)) return false;
    const JValue* m = p.Find("material_id");
    if (!m || !IsStr(*m) || m->str.empty() || m->str.size() > 64) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".material_id invalid");
    const JValue* ff = p.Find("fill_fraction");
    if (!ff || !IsNum(*ff) || !(ff->number_is_int ? ff->number_int > 0 && ff->number_int <= 1 : ff->number_double > 0 && ff->number_double <= 1))
        return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".fill_fraction range");
    const JValue* vs = p.Find("vertices");
    if (!vs || !IsArr(*vs) || vs->arr.size() < 4 || vs->arr.size() > 64) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".vertices count");
    for (size_t i = 0; i < vs->arr.size(); ++i) if (!CheckVec(vs->arr[i], 3, path + ".vertices[" + std::to_string(i) + "]", r)) return false;
    const JValue* ix = p.Find("indices");
    if (!ix || !IsArr(*ix) || ix->arr.size() < 12 || ix->arr.size() > 192) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".indices count");
    for (const auto& x : ix->arr) if (!IsInt(x) || x.number_int < 0) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".indices item invalid");
    const JValue* ts = p.Find("tri_slot");
    if (!ts || !IsArr(*ts) || ts->arr.size() > 64) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".tri_slot invalid");
    for (const auto& x : ts->arr) if (!IsInt(x) || x.number_int < 0) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".tri_slot item invalid");
    return true;
}
bool CheckField(const JValue& f, const std::string& path, ValidationResult& r) {
    if (!CheckKeys(f, {"family","axis","origin","skin_cm","seed","scale_cm","entries"},
                   {"family","axis","origin","skin_cm","seed","scale_cm","entries"}, path, r)) return false;
    const JValue* fam = f.Find("family");
    if (!fam || !IsStr(*fam) || fam->str.empty() || fam->str.size() > 64) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".family invalid");
    if (!CheckVec(*f.Find("axis"), 3, path + ".axis", r)) return false;
    if (!CheckVec(*f.Find("origin"), 3, path + ".origin", r)) return false;
    const JValue* sk = f.Find("skin_cm");
    if (!sk || !IsNum(*sk) || (sk->number_is_int ? sk->number_int < 0 : sk->number_double < 0)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".skin_cm invalid");
    if (!IsInt(*f.Find("seed"))) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".seed invalid");
    const JValue* sc = f.Find("scale_cm");
    if (!sc || !IsNum(*sc) || !(sc->number_is_int ? sc->number_int > 0 : sc->number_double > 0)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".scale_cm invalid");
    const JValue* es = f.Find("entries");
    if (!es || !IsArr(*es) || es->arr.size() < 1 || es->arr.size() > 4) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".entries count");
    for (size_t i = 0; i < es->arr.size(); ++i) {
        const JValue& e = es->arr[i]; std::string ep = path + ".entries[" + std::to_string(i) + "]";
        if (!CheckKeys(e, {"catalog_id","fraction","rho","cp","l"}, {"catalog_id","fraction","rho","cp","l"}, ep, r)) return false;
        const JValue* cid = e.Find("catalog_id");
        if (!cid || !IsStr(*cid) || cid->str.empty() || cid->str.size() > 64) return Fail(r, "SCHEMA_VALIDATION_ERROR", ep + ".catalog_id invalid");
        const JValue* fr = e.Find("fraction");
        if (!fr || !IsNum(*fr) || (fr->number_is_int ? fr->number_int < 0 || fr->number_int > 1 : fr->number_double < 0 || fr->number_double > 1)) return Fail(r, "SCHEMA_VALIDATION_ERROR", ep + ".fraction invalid");
        const JValue* rho = e.Find("rho");
        if (!rho || !IsNum(*rho) || !(rho->number_is_int ? rho->number_int > 0 : rho->number_double > 0)) return Fail(r, "SCHEMA_VALIDATION_ERROR", ep + ".rho invalid");
        for (const char* k : {"cp","l"}) {
            const JValue* v = e.Find(k);
            if (!v || !IsNum(*v) || (v->number_is_int ? v->number_int < 0 : v->number_double < 0)) return Fail(r, "SCHEMA_VALIDATION_ERROR", ep + "." + k + " invalid");
        }
    }
    return true;
}

bool CheckBody(const JValue& b, const std::string& path, ValidationResult& r) {
    std::set<std::string> keys = {"body_id","parent_id","cut_ordinal","role","material_id","transform","linear_velocity_cm_s","angular_velocity_rad_s","mass_kg","internal_energy_j","solid_fraction","state","oxidation_level","magnetization_level","electrical_conductivity","is_burning","remaining_fuel_seconds","fuel_total_seconds","thermal_nodes_initialized","ambient_k","thermal_target","catalog_body","parts","fields"};
    if (!CheckKeys(b, keys, keys, path, r)) return false;
    const JValue* id = b.Find("body_id");
    if (!id || !IsStr(*id) || !IsSafeIdent(id->str, 1, 96, false)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".body_id invalid");
    const JValue* par = b.Find("parent_id");
    if (!par || !(par->type == JValue::Type::Null || (IsStr(*par) && IsSafeIdent(par->str, 1, 96, false))))
        return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".parent_id invalid");
    if (!IsInt(*b.Find("cut_ordinal")) || b.Find("cut_ordinal")->number_int < 0) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".cut_ordinal invalid");
    const JValue* role = b.Find("role");
    static const std::set<std::string> roles = {"Source","Side","Chip","Dust","Tombstone"};
    if (!role || !IsStr(*role) || !roles.count(role->str)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".role invalid");
    const JValue* mat = b.Find("material_id");
    if (!mat || !IsStr(*mat) || mat->str.empty() || mat->str.size() > 64) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".material_id invalid");
    const JValue& tr = *b.Find("transform");
    if (!CheckKeys(tr, {"location_cm","rotation_quat","scale"}, {"location_cm","rotation_quat","scale"}, path + ".transform", r)) return false;
    if (!CheckVec(*tr.Find("location_cm"), 3, path + ".transform.location_cm", r)) return false;
    if (!CheckVec(*tr.Find("rotation_quat"), 4, path + ".transform.rotation_quat", r)) return false;
    const JValue* sc = tr.Find("scale");
    if (!sc || !IsArr(*sc) || sc->arr.size() != 3) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".transform.scale expects 3 positive numbers");
    for (const auto& x : sc->arr) if (!IsNum(x) || !(x.number_is_int ? x.number_int > 0 : x.number_double > 0)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".transform.scale value must be positive");
    if (!CheckVec(*b.Find("linear_velocity_cm_s"), 3, path + ".linear_velocity_cm_s", r)) return false;
    if (!CheckVec(*b.Find("angular_velocity_rad_s"), 3, path + ".angular_velocity_rad_s", r)) return false;
    for (const char* k : {"mass_kg","internal_energy_j"}) {
        const JValue* v = b.Find(k);
        if (!v || !IsNum(*v) || (v->number_is_int ? v->number_int < 0 : v->number_double < 0)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + "." + k + " invalid");
    }
    const JValue* sf = b.Find("solid_fraction");
    if (!sf || !IsNum(*sf) || (sf->number_is_int ? sf->number_int < 0 || sf->number_int > 1 : sf->number_double < 0 || sf->number_double > 1)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".solid_fraction invalid");
    if (!CheckState(*b.Find("state"), path + ".state", r)) return false;
    const JValue* ox = b.Find("oxidation_level");
    if (!ox || !IsNum(*ox) || (ox->number_is_int ? ox->number_int < 0 : ox->number_double < 0)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".oxidation_level invalid");
    if (!IsNum(*b.Find("magnetization_level"))) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".magnetization_level invalid");
    const JValue* ec = b.Find("electrical_conductivity");
    if (!ec || !IsNum(*ec) || (ec->number_is_int ? ec->number_int < 0 : ec->number_double < 0)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".electrical_conductivity invalid");
    for (const char* k : {"is_burning","thermal_nodes_initialized","thermal_target","catalog_body"}) {
        if (b.Find(k)->type != JValue::Type::Bool) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + "." + k + " must be bool");
    }
    for (const char* k : {"remaining_fuel_seconds","fuel_total_seconds","ambient_k"}) {
        const JValue* v = b.Find(k);
        if (!v || !IsNum(*v) || (v->number_is_int ? v->number_int < 0 : v->number_double < 0)) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + "." + k + " invalid");
    }
    const JValue* parts = b.Find("parts");
    if (!parts || !IsArr(*parts) || parts->arr.size() > 64) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".parts invalid");
    for (size_t i = 0; i < parts->arr.size(); ++i) if (!CheckPart(parts->arr[i], path + ".parts[" + std::to_string(i) + "]", r)) return false;
    const JValue* fields = b.Find("fields");
    if (!fields || !IsArr(*fields) || fields->arr.size() > 64) return Fail(r, "SCHEMA_VALIDATION_ERROR", path + ".fields invalid");
    for (size_t i = 0; i < fields->arr.size(); ++i) if (!CheckField(fields->arr[i], path + ".fields[" + std::to_string(i) + "]", r)) return false;
    return true;
}

bool CheckStructural(const JValue& root, ValidationResult& r) {
    std::set<std::string> top = {"envelope_version","identity_namespace","world_id","zone_id","epoch","transaction","provider","generator","payload","integrity"};
    if (!CheckKeys(root, top, top, "$", r)) return false;
    if (!IsStr(*root.Find("envelope_version")) || !IsVersion(root.Find("envelope_version")->str)) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.envelope_version invalid");
    const JValue* ns = root.Find("identity_namespace");
    if (!ns || !IsStr(*ns) || !IsSafeIdent(ns->str, 1, 96, true)) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.identity_namespace invalid");
    for (const char* k : {"world_id","zone_id"}) {
        const JValue* v = root.Find(k);
        if (!v || !IsStr(*v) || !IsSafeStorageId(v->str, 64))
            return Fail(r, "SCHEMA_VALIDATION_ERROR", std::string("$.") + k + " invalid storage identifier");
    }
    if (!IsInt(*root.Find("epoch")) || root.Find("epoch")->number_int < 1) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.epoch invalid");
    const JValue& tx = *root.Find("transaction");
    if (!CheckKeys(tx, {"transaction_id","kind","base_revision","revision","snapshot_fence"},
                   {"transaction_id","kind","base_revision","revision","snapshot_fence"}, "$.transaction", r)) return false;
    if (!IsStr(*tx.Find("transaction_id")) || !IsTxId(tx.Find("transaction_id")->str)) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.transaction.transaction_id invalid");
    const JValue* kind = tx.Find("kind");
    static const std::set<std::string> kinds = {"GENESIS","CUT","BODY_SNAPSHOT","REPAIR","MIGRATION"};
    if (!kind || !IsStr(*kind) || !kinds.count(kind->str)) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.transaction.kind invalid");
    for (const char* k : {"base_revision","revision","snapshot_fence"}) {
        const JValue* v = tx.Find(k);
        int64_t minv = (std::string(k) == "revision") ? 1 : 0;
        if (!v || !IsInt(*v) || v->number_int < minv) return Fail(r, "SCHEMA_VALIDATION_ERROR", std::string("$.transaction.") + k + " invalid");
    }
    const JValue& prov = *root.Find("provider");
    if (!CheckKeys(prov, {"provider_type","provider_version"}, {"provider_type","provider_version"}, "$.provider", r)) return false;
    if (!IsStr(*prov.Find("provider_type")) || prov.Find("provider_type")->str.empty()) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.provider.provider_type invalid");
    if (!IsStr(*prov.Find("provider_version")) || !IsVersion(prov.Find("provider_version")->str)) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.provider.provider_version invalid");
    const JValue& gen = *root.Find("generator");
    const JValue* app = gen.Find("applicability");
    if (!app || !IsStr(*app)) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.generator.applicability missing");
    if (app->str == "NOT_APPLICABLE") {
        if (!CheckKeys(gen, {"applicability","reason_code"}, {"applicability","reason_code"}, "$.generator", r)) return false;
        const JValue* rc = gen.Find("reason_code");
        if (!rc || !IsStr(*rc) || rc->str.empty() || rc->str.size() > 96) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.generator.reason_code invalid");
    } else if (app->str == "APPLICABLE") {
        if (!CheckKeys(gen, {"applicability","generator_id","generator_version","seed","data_version"},
                       {"applicability","generator_id","generator_version","seed","data_version"}, "$.generator", r)) return false;
        for (const char* k : {"generator_id","generator_version","data_version"}) {
            const JValue* v = gen.Find(k);
            if (!v || !IsStr(*v) || !IsSafeIdent(v->str, 1, 96, false)) return Fail(r, "SCHEMA_VALIDATION_ERROR", std::string("$.generator.") + k + " invalid");
        }
        if (!IsInt(*gen.Find("seed"))) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.generator.seed invalid");
    } else return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.generator.applicability invalid");
    const JValue& payload = *root.Find("payload");
    if (!CheckKeys(payload, {"payload_schema_version","root_body_id","bodies"},
                   {"payload_schema_version","root_body_id","bodies"}, "$.payload", r)) return false;
    const JValue* pv = payload.Find("payload_schema_version");
    if (!pv || !IsStr(*pv) || !IsVersion(pv->str)) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.payload.payload_schema_version invalid");
    const JValue* rootId = payload.Find("root_body_id");
    if (!rootId || !IsStr(*rootId) || !IsSafeIdent(rootId->str, 1, 64, false)) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.payload.root_body_id invalid");
    const JValue* bodies = payload.Find("bodies");
    if (!bodies || !IsArr(*bodies) || bodies->arr.size() < 1 || bodies->arr.size() > 512) return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.payload.bodies count invalid");
    for (size_t i = 0; i < bodies->arr.size(); ++i) if (!CheckBody(bodies->arr[i], "$.payload.bodies[" + std::to_string(i) + "]", r)) return false;
    const JValue& integ = *root.Find("integrity");
    if (!CheckKeys(integ, {"checksum_algorithm","canonicalization","checksum_boundary","checksum"},
                   {"checksum_algorithm","canonicalization","checksum_boundary","checksum"}, "$.integrity", r)) return false;
    const std::string& alg = integ.Find("checksum_algorithm")->str;
    const std::string& can = integ.Find("canonicalization")->str;
    const std::string& bound = integ.Find("checksum_boundary")->str;
    const std::string& csum = integ.Find("checksum")->str;
    if (alg != "SHA-256" || can != "WMS-CANONICAL-JSON-1.1" || bound != "envelope_without_integrity" || !IsHex64(csum))
        return Fail(r, "SCHEMA_VALIDATION_ERROR", "$.integrity profile invalid");
    return true;
}

const JValue* BodyFieldState(const JValue& body, const char* key) {
    const JValue* st = body.Find("state");
    return st ? st->Find(key) : nullptr;
}

bool CheckFieldStates(const JValue& root, ParsedEnvelope& out, ValidationResult& r) {
    const JValue& bodies = *root.Find("payload")->Find("bodies");
    for (size_t i = 0; i < bodies.arr.size(); ++i) {
        const JValue& b = bodies.arr[i];
        const std::string bid = b.Find("body_id")->str;
        const std::string role = b.Find("role")->str;
        const bool live = (role == "Source" || role == "Side" || role == "Chip");
        const JValue* hum = BodyFieldState(b, "humidity");
        const JValue* em = BodyFieldState(b, "em_fields");
        const JValue* inj = BodyFieldState(b, "magic_injection_j_by_source");
        auto statusOf = [](const JValue* v) -> std::string { const JValue* s = v ? v->Find("status") : nullptr; return s ? s->str : ""; };
        const std::string hst = statusOf(hum), est = statusOf(em), ist = statusOf(inj);
        if (hst == "UNKNOWN" || hst == "NOT_CAPTURED" || est == "UNKNOWN" || est == "NOT_CAPTURED" || ist == "UNKNOWN" || ist == "NOT_CAPTURED")
            return Fail(r, "UNKNOWN_MANDATORY_STATE", bid + " has UNKNOWN/NOT_CAPTURED mandatory state");
        if (live) {
            if (hst != "VALUE") return Fail(r, "MANDATORY_STATE_NOT_VALUE", bid + ".humidity must be VALUE for live mineral body");
            if (ist != "VALUE") return Fail(r, "MANDATORY_STATE_NOT_VALUE", bid + ".magic_injection_j_by_source must be VALUE for live mineral body");
            if (est != "UNSUPPORTED") return Fail(r, "EM_FIELDS_MUST_BE_EXPLICIT_UNSUPPORTED", bid + ".em_fields must be UNSUPPORTED for current mineral provider");
            const JValue* humv = hum->Find("value");
            if (humv->number_is_int ? (humv->number_int < 0 || humv->number_int > 1) : (humv->number_double < 0 || humv->number_double > 1))
                return Fail(r, "INVALID_HUMIDITY_RANGE", bid + ".humidity value outside [0,1]");
        } else {
            if (hst != "NOT_APPLICABLE" || est != "NOT_APPLICABLE" || ist != "NOT_APPLICABLE")
                return Fail(r, "DEAD_BODY_STATE_NOT_APPLICABLE", bid + " tombstone/dust must use explicit NOT_APPLICABLE state");
        }
    }
    return true;
}

bool CheckLineage(const JValue& root, ParsedEnvelope& out, ValidationResult& r, const FrameSchema& schema) {
    (void)out;
    const JValue& payload = *root.Find("payload");
    const std::string root_id = payload.Find("root_body_id")->str;
    const JValue& bodies = *payload.Find("bodies");
    // duplicate body ids
    std::set<std::string> ids;
    for (const auto& b : bodies.arr) {
        const std::string id = b.Find("body_id")->str;
        if (!ids.insert(id).second) return Fail(r, "DUPLICATE_BODY_ID", id);
    }
    const JValue* rootBody = nullptr;
    for (const auto& b : bodies.arr) if (b.Find("body_id")->str == root_id) rootBody = &b;
    if (!rootBody) return Fail(r, "ROOT_BODY_MISSING", root_id);
    const std::string rootRole = rootBody->Find("role")->str;
    if (rootRole != "Source" && rootRole != "Tombstone") return Fail(r, "ROOT_ROLE_INVALID", rootRole);
    for (const auto& b : bodies.arr) {
        const std::string bid = b.Find("body_id")->str;
        const std::string role = b.Find("role")->str;
        const std::string mat = b.Find("material_id")->str;
        const JValue& parts = *b.Find("parts");
        const JValue& fields = *b.Find("fields");
        if (parts.arr.size() != fields.arr.size()) return Fail(r, "PARTS_FIELDS_MISMATCH", bid);
        if (role == "Tombstone" || role == "Dust") {
            if (!parts.arr.empty() || !fields.arr.empty()) return Fail(r, "TOMBSTONE_OR_DUST_HAS_GEOMETRY", bid);
        } else {
            if (parts.arr.empty() || fields.arr.empty()) return Fail(r, "LIVE_BODY_MISSING_GEOMETRY", bid);
        }
        if (mat != schema.material) return Fail(r, "UNSUPPORTED_MATERIAL", bid + ":" + mat);
        const JValue* par = b.Find("parent_id");
        if (root_id!=kRootBodyId &&
            ((par->type==JValue::Type::Null)!=(bid==root_id)))
            return Fail(r,"INVALID_MINERAL_ROOT",bid);
        if (par->type == JValue::Type::Null) {
            if (role != "Source" && role != "Tombstone") return Fail(r, "INVALID_ROOT_ROLE", bid + ":" + role);
        } else {
            const std::string pid = par->str;
            const JValue* parent = nullptr;
            for (const auto& pb : bodies.arr) if (pb.Find("body_id")->str == pid) parent = &pb;
            if (!parent) return Fail(r, "PARENT_MISSING", bid + "->" + pid);
            if (parent->Find("role")->str != "Tombstone") return Fail(r, "PARENT_NOT_TOMBSTONE", bid + "->" + pid);
            const std::string prefix = pid + ".c1.";
            if (bid.size() <= prefix.size() || bid.compare(0, prefix.size(), prefix) != 0)
                return Fail(r, "INVALID_CHILD_ID_PREFIX", bid + " vs " + prefix);
        }
        out.all_body_ids.push_back(bid);
    }
    // Tombstones: exactly 2 .c1.s*, 1 Dust, chips allowed; nested tombstone side is allowed as re-cut half.
    for (const auto& b : bodies.arr) {
        if (b.Find("role")->str != "Tombstone") continue;
        const std::string bid = b.Find("body_id")->str;
        int sides = 0, dust = 0;
        for (const auto& c : bodies.arr) {
            const JValue* par = c.Find("parent_id");
            if (par->type != JValue::Type::String || par->str != bid) continue;
            const std::string cid = c.Find("body_id")->str;
            const std::string role = c.Find("role")->str;
            if (cid.rfind(bid + ".c1.s", 0) == 0) {
                ++sides;
                if (role != "Side" && role != "Chip" && role != "Tombstone")
                    return Fail(r, "INVALID_TOMBSTONE_CHILD_ROLE", cid + ":" + role);
            } else if (role == "Dust") {
                ++dust;
            }
        }
        if (sides != 2 || dust != 1)
            return Fail(r, "TOMBSTONE_CHILDREN_INCOMPLETE", bid + " sides=" + std::to_string(sides) + " dust=" + std::to_string(dust));
        out.tombstone_ids.push_back(bid);
    }
    return true;
}

} // namespace

std::string EffectiveChecksum(const JValue& envelope) {
    return Sha256Hex(CanonicalJsonWithoutTopIntegrity(envelope));
}

static bool ParseAndValidateEnvelopeImpl(const std::string& raw_bytes, ParsedEnvelope& out,
                                         ValidationResult& res,
                                         const EnvelopeValidationContext& ctx) {
    out = ParsedEnvelope{};
    res = ValidationResult{};
    if (raw_bytes.size() > kReadHardLimitBytes)
        return Fail(res, "INPUT_TOO_LARGE", "raw input exceeds read hard limit");
    if (!ParseJsonStrict(raw_bytes, out.doc, res.code, res.detail))
        return false;
    out.canonical_complete = CanonicalJson(out.doc);
    if (out.canonical_complete.size() > kCanonicalEnvelopeCapBytes)
        return Fail(res, "ENVELOPE_TOO_LARGE", "canonical envelope exceeds 4 MiB candidate cap");
    if (!CheckStructural(out.doc, res)) return false;
    const auto schema=SchemaFor(ctx.family);
    if(ctx.family!=FrameFamily::Copper && out.doc.Find("zone_id")->str!=schema.zone)
        return Fail(res,"ZONE_SCOPE_MISMATCH",schema.zone);

    if (out.doc.Find("envelope_version")->str != kEnvelopeVersion)
        return Fail(res, "UNSUPPORTED_ENVELOPE_VERSION", out.doc.Find("envelope_version")->str);
    if (out.doc.Find("provider")->Find("provider_type")->str != schema.provider)
        return Fail(res, "UNSUPPORTED_PROVIDER_TYPE", out.doc.Find("provider")->Find("provider_type")->str);
    if (out.doc.Find("provider")->Find("provider_version")->str != kProviderVersion)
        return Fail(res, "UNSUPPORTED_PROVIDER_VERSION", out.doc.Find("provider")->Find("provider_version")->str);
    if (out.doc.Find("payload")->Find("payload_schema_version")->str != kPayloadSchemaVersion)
        return Fail(res, "UNSUPPORTED_PAYLOAD_SCHEMA_VERSION", out.doc.Find("payload")->Find("payload_schema_version")->str);
    if (out.doc.Find("identity_namespace")->str != schema.identity)
        return Fail(res, "UNSUPPORTED_IDENTITY_NAMESPACE", out.doc.Find("identity_namespace")->str);

    out.canonical_without_integrity = CanonicalJsonWithoutTopIntegrity(out.doc);
    const std::string expected_checksum = Sha256Hex(out.canonical_without_integrity);
    const std::string actual_checksum = out.doc.Find("integrity")->Find("checksum")->str;
    if (expected_checksum != actual_checksum)
        return Fail(res, "CHECKSUM_MISMATCH", "canonical SHA-256 differs from integrity.checksum");

    const JValue& tx = *out.doc.Find("transaction");
    const JValue& payload = *out.doc.Find("payload");
    const std::string kind = tx.Find("kind")->str;
    const int64_t base = tx.Find("base_revision")->number_int;
    const int64_t rev = tx.Find("revision")->number_int;
    const int64_t fence = tx.Find("snapshot_fence")->number_int;
    const std::string rootId = payload.Find("root_body_id")->str;
    if (rootId != schema.root)
        return Fail(res, "ROOT_BODY_INVALID", rootId);
    if (kind == "GENESIS") {
        if (base != 0 || rev != 1) return Fail(res, "INVALID_GENESIS_REVISION", "GENESIS requires base=0 revision=1");
    } else if (kind == "CUT" || kind == "BODY_SNAPSHOT") {
        if (base < 1 || rev != base + 1) return Fail(res, "INVALID_REVISION_SEQUENCE", "normal transaction requires base>=1 and revision=base+1");
    } else if (kind == "MIGRATION" || kind == "REPAIR") {
        const bool newEpoch = (base == 0 && rev == 1);
        if (!newEpoch && rev != base + 1) return Fail(res, "INVALID_REVISION_SEQUENCE", "repair/migration requires revision=base+1 or new-epoch base=0 revision=1");
    } else {
        return Fail(res, "UNSUPPORTED_TRANSACTION_KIND", kind);
    }
    if (ctx.provider_current_fence >= 0 && fence != ctx.provider_current_fence)
        return Fail(res, "STALE_SNAPSHOT_FENCE", "snapshot_fence differs from provider current fence");
    if (!ctx.expected_world_id.empty() && out.doc.Find("world_id")->str != ctx.expected_world_id)
        return Fail(res, "WORLD_SCOPE_MISMATCH", out.doc.Find("world_id")->str);
    if (!ctx.expected_zone_id.empty() && out.doc.Find("zone_id")->str != ctx.expected_zone_id)
        return Fail(res, "WORLD_SCOPE_MISMATCH", out.doc.Find("zone_id")->str);
    if (!ctx.expected_namespace.empty() && out.doc.Find("identity_namespace")->str != ctx.expected_namespace)
        return Fail(res, "UNSUPPORTED_IDENTITY_NAMESPACE", out.doc.Find("identity_namespace")->str);

    if (!CheckLineage(out.doc, out, res, schema)) return false;
    if (!CheckFieldStates(out.doc, out, res)) return false;

    out.meta.world_id = out.doc.Find("world_id")->str;
    out.meta.zone_id = out.doc.Find("zone_id")->str;
    out.meta.identity_namespace = out.doc.Find("identity_namespace")->str;
    out.meta.epoch = out.doc.Find("epoch")->number_int;
    out.meta.revision = rev;
    out.meta.base_revision = base;
    out.meta.snapshot_fence = fence;
    out.meta.transaction_id = tx.Find("transaction_id")->str;
    out.meta.transaction_kind = kind;
    out.meta.provider_type = out.doc.Find("provider")->Find("provider_type")->str;
    out.meta.provider_version = out.doc.Find("provider")->Find("provider_version")->str;
    out.meta.payload_schema_version = payload.Find("payload_schema_version")->str;
    out.meta.checksum_sha256 = actual_checksum;
    out.meta.canonical_bytes = out.canonical_complete.size();
    res.ok = true; res.code.clear(); res.detail.clear();
    return true;
}

bool ParseAndValidateEnvelope(const std::string& raw_bytes, ParsedEnvelope& out,
                              ValidationResult& res,
                              const EnvelopeValidationContext& ctx) {
#if defined(_CPPUNWIND)
    try {
        return ParseAndValidateEnvelopeImpl(raw_bytes, out, res, ctx);
    } catch (const std::bad_alloc&) {
        out = ParsedEnvelope{};
        res = ValidationResult{};
        res.ok = false;
        res.code = "RESOURCE_LIMIT";
        res.detail = "allocation failed during envelope validation";
        return false;
    }
#else
    return ParseAndValidateEnvelopeImpl(raw_bytes, out, res, ctx);
#endif
}

bool ParseStoredEnvelope(const std::string& bytes, ParsedEnvelope& out, ValidationResult& res) {
    return ParseAndValidateEnvelope(bytes, out, res, EnvelopeValidationContext{});
}

} // namespace wms
