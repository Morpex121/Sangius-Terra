// WORLD-SIMULATION-NATIVE-1: mutation/fault controls proving invariants are checked.
// Baseline is verified with no fault; each of 11 named mutants must break its
// targeted invariant in-process using FWsFaultGuard (no production activation).
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "WorldSimNative/WorldSimNativeAgents.h"
#include "WorldSimNative/WorldSimNativeEconomy.h"
#include "WorldSimNative/WorldSimNativeEvents.h"
#include "WorldSimNative/WorldSimNativeFaults.h"
#include "WorldSimNative/WorldSimNativeRegion.h"
#include "WorldSimNative/WorldSimNativeSociety.h"
#include "WorldSimNative/WorldSimNativeStore.h"
#include "WorldSimNative/WorldSimNativeWorldgen.h"

#include <cmath>
#include <string>
#include <vector>

namespace WsNativeMutationTest
{
    using namespace WorldSimNative;

    void AppendBuildLog(FWsEventLog& Log)
    {
        FWsAppendResult R;
        FWsJson P1 = FWsJson::MakeObject();
        P1.Set("id", FWsJson::MakeString("ent_a")); P1.Set("x_m", FWsJson::MakeDouble(-5.0));
        P1.Set("region", FWsJson::MakeString("R_A"));
        FWsJson P2 = FWsJson::MakeObject();
        P2.Set("id", FWsJson::MakeString("ent_b")); P2.Set("x_m", FWsJson::MakeDouble(5.0));
        P2.Set("region", FWsJson::MakeString("R_B"));
        FWsJson P3 = FWsJson::MakeObject();
        P3.Set("material", FWsJson::MakeString("grain")); P3.Set("from", FWsJson::MakeString("src"));
        P3.Set("to", FWsJson::MakeString("dst")); P3.Set("amount_kg", FWsJson::MakeDouble(12.5));
        FWsJson P4 = FWsJson::MakeObject();
        P4.Set("id", FWsJson::MakeString("ent_a")); P4.Set("x_m", FWsJson::MakeDouble(1.0));
        P4.Set("region", FWsJson::MakeString("R_B"));
        FWsJson P5 = FWsJson::MakeObject();
        P5.Set("seconds", FWsJson::MakeDouble(30.0));
        Log.Append(WsMakeEvent("entity.created", P1, 0.0, "create-a"), R);
        Log.Append(WsMakeEvent("entity.created", P2, 0.0, "create-b"), R);
        Log.Append(WsMakeEvent("stock.transferred", P3, 10.0, "move-1"), R);
        Log.Append(WsMakeEvent("entity.moved", P4, 20.0, "move-a"), R);
        Log.Append(WsMakeEvent("clock.advanced", P5, 30.0, "clock-1"), R);
    }

    // Each helper returns true when the TARGETED invariant holds.
    bool InvWorldgenOrder()
    {
        const auto Coords = WsWorldgenAllDiscCoords();
        std::vector<std::pair<int32_t, int32_t>> Rev(Coords.rbegin(), Coords.rend());
        return WsWorldgenGenerate(1337).StateHash == WsWorldgenGenerate(1337, &Rev).StateHash;
    }
    bool InvEventDedupe()
    {
        FWsEventLog Log;
        AppendBuildLog(Log);
        FWsJson P = FWsJson::MakeObject();
        P.Set("material", FWsJson::MakeString("grain")); P.Set("from", FWsJson::MakeString("src"));
        P.Set("to", FWsJson::MakeString("dst")); P.Set("amount_kg", FWsJson::MakeDouble(12.5));
        FWsAppendResult R;
        Log.Append(WsMakeEvent("stock.transferred", P, 10.0, "move-1"), R);
        return R.Status == "duplicate_noop" && Log.GetEvents().size() == 5 && Log.NextSeq() == 6;
    }
    bool InvEventHashChain()
    {
        FWsEventLog Log;
        AppendBuildLog(Log);
        std::vector<FWsJson> Tampered = Log.GetEvents();
        Tampered[2].Find("payload")->Find("amount_kg")->DoubleValue = 999.0;
        return WsVerifyEventChain(Tampered).Error == EWsEventError::Chain;
    }
    bool InvMigrationIds()
    {
        FWsEventLog Log;
        AppendBuildLog(Log);
        const FWsReplayResult Full = WsReplayFromGenesis(Log.GetEvents());
        const FWsJson Legacy = WsMakeLegacyV1Snapshot(Full.State, Log.GetHeadHash(), 5);
        const FWsMigrateResult Mig = WsMigrateSnapshot(Legacy);
        return Mig.Error == EWsEventError::None
            && WsJsonEqual(*Full.State.Find("entities"), *Mig.Snapshot.Find("state")->Find("entities"));
    }
    bool InvRegionExactlyOnce()
    {
        FWsJson W = WsRegionNewWorld();
        std::string Err;
        WsRegionAdvanceTo(W, 10.0, Err);
        return W.Find("transfers")->ArrayValue.size() == 1
            && std::fabs(WsRegionTotalCargo(W) - 50.0) <= 1e-12
            && WsRegionObjectMembershipCount(W) == 1;
    }
    bool InvTransitionNoDoubleCount()
    {
        const double Horizon = 1000.0;
        const FWsEconNetwork Net = WsEconMakeDefaultNetwork(Horizon);
        bool bOk = false; std::string Err;
        const FWsEconResult Oracle = WsEconSimulateEventDriven(Net, Horizon, bOk, Err);
        const double TotalSource = Oracle.Sim.Ledger.at("grain").SourceIn;
        FWsEconSim Sim;
        Sim.Init(Net);
        Sim.AdvanceEvent(400.0, bOk, Err);
        Sim.AdvanceActive(700.0, 1.0, bOk, Err);
        Sim.AdvanceEvent(Horizon, bOk, Err);
        FWsEconResult R;
        R.Sim = Sim;
        R.Residual = WsEconLedgerResidual(Net, Sim.Stocks, Sim.Ledger);
        R.StateHash = Sim.StateHash();
        return WsEconRelErrorVsOracle(R, Oracle, TotalSource) <= 1e-9
            && std::fabs(Sim.TotalIntegratedS - Horizon) <= 1e-9;
    }
    bool InvEconomyMass()
    {
        const FWsEconNetwork Net = WsEconMakeDefaultNetwork();
        bool bOk = false; std::string Err;
        const FWsEconResult R = WsEconSimulateEventDriven(Net, -1.0, bOk, Err);
        return bOk && R.Residual.WorstRel <= 1e-9;
    }
    bool InvAgentsBudget()
    {
        const FWsAgentSummary S = WsAgentsRunEventDriven(40, 11);
        return S.MaxApSpentInADay <= WsAgentBudgetApPerDay && S.MaxDecisionsInFrame <= WsAgentMaxDecisionsPerFrame;
    }
    bool InvStoreCrash()
    {
        const std::string Root = WsStoreMakeTestRoot();
        FWsTestStore Store(Root);
        FWsJson A = FWsJson::MakeObject();
        A.Set("generation_name", FWsJson::MakeString("A")); A.Set("value", FWsJson::MakeInt(1));
        FWsJson B = FWsJson::MakeObject();
        B.Set("generation_name", FWsJson::MakeString("B")); B.Set("value", FWsJson::MakeInt(2));
        Store.Commit(A);
        Store.Commit(B, "after_gen_replace");
        FWsTestStore Fresh(Root);
        const FWsStoreRecoverResult R = Fresh.Recover();
        const bool bOk = R.bOk && R.Payload.Find("generation_name")->StringValue == "A";
        Fresh.Cleanup();
        return bOk;
    }
    bool InvSocietyLedger()
    {
        const FWsEmpireResult R = WsSocietyRunEmpire("life", 1000, 730);
        return R.LedgerResidualRel <= 1e-9;
    }
    bool InvEconomyCausal()
    {
        const FWsEconNetwork Net = WsEconMakeDefaultNetwork();
        bool bOk = false; std::string Err;
        const FWsEconResult Oracle = WsEconSimulateEventDriven(Net, -1.0, bOk, Err);
        const FWsCausalTrace T = WsEconCausalTrace(Net, Oracle.Sim);
        return T.RootCause == "grain_field" && T.bAttributionComplete;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWsNativeMutationControlsTest,
    "Game.WorldSim.Mutations.AllElevenMutantsBreakTargetedInvariants",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWsNativeMutationControlsTest::RunTest(const FString& Parameters)
{
    using namespace WorldSimNative;
    using namespace WsNativeMutationTest;
    struct FInvDef { const char* MutantName; bool (*Invariant)(); };
    const FInvDef Defs[11] = {
        {"worldgen_global_rng", &InvWorldgenOrder},
        {"event_no_dedupe", &InvEventDedupe},
        {"event_skip_hash_chain", &InvEventHashChain},
        {"migration_drop_id", &InvMigrationIds},
        {"region_cross_duplicate", &InvRegionExactlyOnce},
        {"transition_double_tick", &InvTransitionNoDoubleCount},
        {"economy_create_mass", &InvEconomyMass},
        {"agents_ignore_budget", &InvAgentsBudget},
        {"store_nonatomic_no_checksum", &InvStoreCrash},
        {"society_inject_grain", &InvSocietyLedger},
        {"economy_mutate_causal_root", &InvEconomyCausal},
    };
    int32_t MutantsKilled = 0;
    for (const FInvDef& Def : Defs)
    {
        const EWsFault Fault = WsFaultFromName(Def.MutantName);
        TestTrue(TEXT("fault name recognized"), Fault != EWsFault::None);
        bool bBaseline = false;
        {
            const FWsFaultGuard Guard(EWsFault::None);
            bBaseline = Def.Invariant();
        }
        TestTrue(TEXT("baseline invariant passes with fault off"), bBaseline);
        bool bMutant = true;
        {
            const FWsFaultGuard Guard(Fault);
            bMutant = Def.Invariant();
        }
        TestFalse(TEXT("mutant breaks targeted invariant"), bMutant);
        if (bBaseline && !bMutant) ++MutantsKilled;
    }
    TestEqual(TEXT("mutation score 11/11"), MutantsKilled, 11);
    return true;
}

#endif
