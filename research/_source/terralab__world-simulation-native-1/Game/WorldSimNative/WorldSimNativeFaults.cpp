#include "WorldSimNative/WorldSimNativeFaults.h"

namespace WorldSimNative
{
    namespace WsFaultDetail
    {
        EWsFault GWsCurrentFault = EWsFault::None;
    }

    EWsFault WsFaultFromName(const std::string& Name)
    {
        if (Name == "worldgen_global_rng") return EWsFault::WorldgenGlobalRng;
        if (Name == "event_no_dedupe") return EWsFault::EventNoDedupe;
        if (Name == "event_skip_hash_chain") return EWsFault::EventSkipHashChain;
        if (Name == "migration_drop_id") return EWsFault::MigrationDropId;
        if (Name == "region_cross_duplicate") return EWsFault::RegionCrossDuplicate;
        if (Name == "transition_double_tick") return EWsFault::TransitionDoubleTick;
        if (Name == "economy_create_mass") return EWsFault::EconomyCreateMass;
        if (Name == "agents_ignore_budget") return EWsFault::AgentsIgnoreBudget;
        if (Name == "store_nonatomic_no_checksum") return EWsFault::StoreNonatomicNoChecksum;
        if (Name == "society_inject_grain") return EWsFault::SocietyInjectGrain;
        if (Name == "economy_mutate_causal_root") return EWsFault::EconomyMutateCausalRoot;
        return EWsFault::None;
    }

    const char* WsFaultName(EWsFault Fault)
    {
        switch (Fault)
        {
        case EWsFault::WorldgenGlobalRng: return "worldgen_global_rng";
        case EWsFault::EventNoDedupe: return "event_no_dedupe";
        case EWsFault::EventSkipHashChain: return "event_skip_hash_chain";
        case EWsFault::MigrationDropId: return "migration_drop_id";
        case EWsFault::RegionCrossDuplicate: return "region_cross_duplicate";
        case EWsFault::TransitionDoubleTick: return "transition_double_tick";
        case EWsFault::EconomyCreateMass: return "economy_create_mass";
        case EWsFault::AgentsIgnoreBudget: return "agents_ignore_budget";
        case EWsFault::StoreNonatomicNoChecksum: return "store_nonatomic_no_checksum";
        case EWsFault::SocietyInjectGrain: return "society_inject_grain";
        case EWsFault::EconomyMutateCausalRoot: return "economy_mutate_causal_root";
        case EWsFault::None: return "none";
        }
        return "none";
    }

    EWsFault WsCurrentFault() { return WsFaultDetail::GWsCurrentFault; }
    bool WsIsFault(EWsFault Fault) { return Fault != EWsFault::None && WsFaultDetail::GWsCurrentFault == Fault; }

    FWsFaultGuard::FWsFaultGuard(EWsFault InFault)
        : Previous(WsFaultDetail::GWsCurrentFault)
    {
        WsFaultDetail::GWsCurrentFault = InFault;
    }

    FWsFaultGuard::~FWsFaultGuard()
    {
        WsFaultDetail::GWsCurrentFault = Previous;
    }
}
