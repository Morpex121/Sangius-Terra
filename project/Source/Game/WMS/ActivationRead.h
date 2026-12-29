#pragma once
#include "wms_storage.h"

namespace TerraActivation
{
    // Storage thread only. The caller must retain BOTH leases through publication,
    // including the no-history branch. Preflight Open is never a spawn decision.
    inline bool ReadCurrent(wms::DurableStore& store, const wms::OpenResult& preflight,
        wms::SessionLease& session, wms::HandoffLease& handoff, wms::OpenResult& current,
        std::string& raw, std::string& code, std::string& detail)
    {
        if (session.held() || handoff.held()) { code="LEASE_ALREADY_HELD"; return false; }
        using K=wms::RecoveryKind;
        if (preflight.kind!=K::COMMITTED_OK && preflight.kind!=K::BOOTSTRAP)
        { code=preflight.code; detail=preflight.detail; return false; }
        if (!store.AcquireSessionLease(0,session,code,detail)) return false;
        if (!store.AcquireHandoffLease(1000,handoff,code,detail)) { session.Close(); return false; }
        current=store.OpenAndReadUnderLease(handoff,raw);
        const bool wasEmpty=preflight.kind==K::BOOTSTRAP;
        if (current.kind==K::BOOTSTRAP && wasEmpty && !current.has_current && raw.empty()) return true;
        if (current.kind==K::COMMITTED_OK && current.has_current && !raw.empty())
        {
            const auto& a=preflight.current;
            const auto& b=current.current;
            if (wasEmpty || b.epoch>a.epoch || (b.epoch==a.epoch && (b.revision>a.revision ||
                (b.revision==a.revision && b.transaction_id==a.transaction_id &&
                 b.checksum_sha256==a.checksum_sha256 && b.generation_id==a.generation_id)))) return true;
            code="ACTIVATION_REVISION_CONFLICT";
        }
        else { code=current.kind==K::BOOTSTRAP ? "ACTIVATION_HISTORY_LOST" : current.code; detail=current.detail; }
        raw.clear();
        handoff.Close();
        session.Close();
        return false;
    }
}

