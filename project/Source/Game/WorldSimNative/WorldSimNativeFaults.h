// WORLD-SIMULATION-NATIVE-1: test-only mutation switches, default OFF.
// Production code never sets a fault; tests use FWsFaultGuard (RAII) around
// negative mutation scenarios. No environment variable, no global activation.
#pragma once

#include <cstdint>
#include <optional>
#include <string>

namespace WorldSimNative
{
    enum class EWsFault : uint8_t
    {
        None = 0,
        WorldgenGlobalRng,
        EventNoDedupe,
        EventSkipHashChain,
        MigrationDropId,
        RegionCrossDuplicate,
        TransitionDoubleTick,
        EconomyCreateMass,
        AgentsIgnoreBudget,
        StoreNonatomicNoChecksum,
        SocietyInjectGrain,
        EconomyMutateCausalRoot,
    };

    EWsFault WsFaultFromName(const std::string& Name);
    const char* WsFaultName(EWsFault Fault);
    EWsFault WsCurrentFault();
    bool WsIsFault(EWsFault Fault);

    // Test-only RAII scope. A nested guard restores the previous fault on exit.
    class FWsFaultGuard
    {
    public:
        explicit FWsFaultGuard(EWsFault InFault);
        ~FWsFaultGuard();
        FWsFaultGuard(const FWsFaultGuard&) = delete;
        FWsFaultGuard& operator=(const FWsFaultGuard&) = delete;

    private:
        EWsFault Previous = EWsFault::None;
    };
}
