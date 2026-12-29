#pragma once
#include "wms_json.h"

#include <cstdint>
#include <string>
#include <vector>
#include <utility>

namespace wms {
constexpr const char* kEnvelopeVersion = "1.1";
constexpr const char* kProviderType = "GAME_COPPER_BODY_ZONE";
constexpr const char* kProviderVersion = "1.1";
constexpr const char* kPayloadSchemaVersion = "1.1";
constexpr const char* kIdentityNamespace = "TERRALAB/COPPER_BODY";
constexpr const char* kRootBodyId = "TT5_Copper";

struct EnvelopeMeta {
    std::string world_id;
    std::string zone_id;
    std::string identity_namespace;
    int64_t epoch = 0;
    int64_t revision = 0;
    int64_t base_revision = 0;
    int64_t snapshot_fence = 0;
    std::string transaction_id;
    std::string transaction_kind;
    std::string provider_type;
    std::string provider_version;
    std::string payload_schema_version;
    std::string checksum_sha256;
    size_t canonical_bytes = 0;
};

struct ParsedEnvelope {
    JValue doc;
    EnvelopeMeta meta;
    std::string canonical_complete;          // canonical bytes including integrity
    std::string canonical_without_integrity; // checksum boundary bytes
    std::vector<std::string> tombstone_ids;
    std::vector<std::string> all_body_ids;
};

struct ValidationResult {
    bool ok = false;
    std::string code;
    std::string detail;
};

// Selected by the world owner, never inferred from untrusted envelope bytes.
// The independent 01C store and default parser remain copper-only.
// Historical families describe existing wire formats only. All plan-owned
// resources share one provider, with scope supplied by the verified plan.
struct FrameFamily {
    enum Kind { Copper, Granite, Basalt, Catalog };
    Kind kind;
    std::string root, material;
    FrameFamily(Kind inKind=Copper) : kind(inKind) {}
    FrameFamily(std::string id,std::string mat) : kind(Catalog),root(std::move(id)),material(std::move(mat)) {}
    bool operator==(Kind k) const {return kind==k;}
    bool operator!=(Kind k) const {return kind!=k;}
};
struct FrameSchema {
    const char* provider;
    const char* identity;
    const char* root;
    const char* material;
    const char* zone;
};
inline FrameSchema SchemaFor(const FrameFamily& Family) {
    switch (Family.kind) {
    case FrameFamily::Catalog: return {"GAME_CATALOG_BODY_ZONE","TERRALAB/CATALOG_BODY",Family.root.c_str(),Family.material.c_str(),"WGS_v1"};
    case FrameFamily::Granite: return {"GAME_GRANITE_BODY_ZONE","TERRALAB/GRANITE_BODY","TT3_Granite","Granite","TT3_v1"};
    case FrameFamily::Basalt: return {"GAME_BASALT_BODY_ZONE","TERRALAB/BASALT_BODY","TT4_Basalt","Basalt","TT4_v1"};
    default: return {kProviderType,kIdentityNamespace,kRootBodyId,"Copper","TT5_v1"};
    }
}

struct EnvelopeValidationContext {
    int64_t provider_current_fence = -1; // >=0 => check snapshot_fence equals this
    std::string expected_world_id;
    std::string expected_zone_id;
    std::string expected_namespace;
    FrameFamily family = FrameFamily::Copper;
};

// Strict parse + structural (schema-equivalent v1.1) + semantic validation.
// On refusal no state is mutated; caller must not persist the payload.
bool ParseAndValidateEnvelope(const std::string& raw_bytes, ParsedEnvelope& out,
                              ValidationResult& res,
                              const EnvelopeValidationContext& ctx = {});

// Parse/validate already-canonical stored generation bytes; does not check fence context.
bool ParseStoredEnvelope(const std::string& bytes, ParsedEnvelope& out, ValidationResult& res);

std::string EffectiveChecksum(const JValue& envelope);

} // namespace wms
