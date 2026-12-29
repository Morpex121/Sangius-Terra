#include "Remediation2Contracts.h"
#if WITH_DEV_AUTOMATION_TESTS


#include <algorithm>
#include <cmath>
#include <set>
#include <string>

namespace CrossSystemRemediation2
{
namespace
{
bool Near(double A, double B, double Tol = 1e-10)
{
    return std::fabs(A - B) <= Tol * std::max(1.0, std::max(std::fabs(A), std::fabs(B)));
}

bool Fail(std::string& Out, const char* Tag)
{
    Out = Tag;
    return false;
}

FObject MakeObj(const std::string& Id, const std::string& Owner, double Mass,
    double Px, double H, double Vol)
{
    FObject O;
    O.Id = Id;
    O.Owner = Owner;
    O.Mass = Mass;
    O.EnthalpyJ = H;
    O.VolumeM3 = Vol;
    O.MomentumKgMps = {Px, 0.0, 0.0};
    O.AngularMomentumKgM2ps = {0.0, 0.0, 0.0};
    return O;
}

bool TestE17(std::string& Out)
{
    FStateStore S;
    S.AddObject(MakeObj("a", "R1", 2.0, 0.0, 10.0, 0.001));
    S.AddObject(MakeObj("b", "R2", 3.0, 0.0, 15.0, 0.002));
    const uint64_t H0 = S.StateDigest();
    FProposal Bad;
    Bad.OpId = "op-1";
    Bad.IdemKey = "k-1";
    Bad.ExpectedEpoch = S.Epoch;
    Bad.Transfers = {
        {"a", "R1", "R2", "", 1.0, 0.0},
        {"b", "R1", "R2", "", 1.0, 0.0},
    };
    const FResult R = S.Execute(Bad);
    if (R.Code != EStatus::OwnerConflict) return Fail(Out, "E17_reject");
    if (S.StateDigest() != H0 || !S.Pending.empty() || !S.Journal.empty())
        return Fail(Out, "E17_state_unchanged");
    FProposal Swap;
    Swap.OpId = "op-2";
    Swap.IdemKey = "k-2";
    Swap.ExpectedEpoch = S.Epoch;
    Swap.Transfers = {
        {"a", "R1", "R2", "", 1.0, 0.0},
        {"b", "R2", "R1", "", 1.0, 0.0},
    };
    const FResult RF = S.Execute(Swap, true);
    if (RF.Code != EStatus::InjectedFailure) return Fail(Out, "E17_injected");
    if (S.StateDigest() != H0 || !S.Pending.empty()) return Fail(Out, "E17_rollback");
    return true;
}

bool TestE18(std::string& Out)
{
    FStateStore S;
    S.Epoch = 7;
    S.AddObject(MakeObj("a", "R1", 5.0, 0.0, 20.0, 0.002));
    FProposal P;
    P.OpId = "op-1";
    P.IdemKey = "k-1";
    P.ExpectedEpoch = 7;
    P.Transfers = {{"a", "R1", "R2", "a_child", 0.2, 0.0}};
    const FResult R1 = S.Execute(P);
    if (R1.Code != EStatus::Ok) return Fail(Out, "E18_first");
    const uint64_t H1 = S.StateDigest();
    const FResult R2 = S.Execute(P);
    if (R2.Code != EStatus::Ok || !R2.bReplayed || S.StateDigest() != H1)
        return Fail(Out, "E18_duplicate");
    FProposal Conflict = P;
    Conflict.OpId = "op-2";
    Conflict.Transfers = {{"a", "R1", "R3", "a_child2", 0.5, 0.0}};
    if (S.Execute(Conflict).Code != EStatus::IdemConflict) return Fail(Out, "E18_conflict");
    FProposal Stale = P;
    Stale.OpId = "op-3";
    Stale.IdemKey = "k-3";
    Stale.ExpectedEpoch = 6;
    if (S.Execute(Stale).Code != EStatus::StaleEpoch) return Fail(Out, "E18_stale");
    return true;
}

bool TestE19(std::string& Out)
{
    FStateStore S;
    FObject Src = MakeObj("src", "R1", 10.0, 20.0, 1000.0, 0.01);
    Src.SpeciesMol["Fe"] = 1.8;
    Src.SpeciesMol["C"] = 0.2;
    Src.AngularMomentumKgM2ps = {0.0, 0.0, 4.0};
    FObject Dst = MakeObj("dst", "R2", 2.0, -4.0, 100.0, 0.002);
    Dst.SpeciesMol["Fe"] = 0.2;
    Dst.SpeciesMol["C"] = 0.0;
    S.AddObject(Src);
    S.AddObject(Dst);
    FProposal P;
    P.OpId = "op-1";
    P.IdemKey = "k-1";
    P.ExpectedEpoch = 0;
    P.Transfers = {{"src", "R1", "R2", "dst", 0.25, 0.0}};
    if (S.Execute(P).Code != EStatus::Ok) return Fail(Out, "E19_commit");
    const FObject& A = S.Objects.at("src");
    const FObject& B = S.Objects.at("dst");
    if (!Near(A.Mass + B.Mass, 12.0)) return Fail(Out, "E19_mass");
    if (!Near(A.MomentumKgMps.X + B.MomentumKgMps.X, 16.0)) return Fail(Out, "E19_p");
    if (!Near(A.EnthalpyJ + B.EnthalpyJ, 1100.0)) return Fail(Out, "E19_H");
    if (!Near(A.SpeciesMol.at("Fe") + B.SpeciesMol.at("Fe"), 2.0))
        return Fail(Out, "E19_species");
    const uint64_t H1 = S.StateDigest();
    FProposal Over;
    Over.OpId = "op-2";
    Over.IdemKey = "k-2";
    Over.ExpectedEpoch = S.Epoch;
    Over.Transfers = {{"src", "R1", "R2", "dst", 0.0, 100.0}};
    if (S.Execute(Over).Code != EStatus::Overdraw || S.StateDigest() != H1)
        return Fail(Out, "E19_overdraw");
    return true;
}

bool TestE20(std::string& Out)
{
    FStateStore S;
    S.AddObject(MakeObj("a", "R1", 5.0, 0.0, 20.0, 0.002));
    FProposal P;
    P.OpId = "op-1";
    P.IdemKey = "k-1";
    P.ExpectedEpoch = 0;
    P.Transfers = {{"a", "R1", "R2", "a_child", 0.2, 0.0}};
    if (S.Execute(P).Code != EStatus::Ok) return Fail(Out, "E20_commit");
    S.Pending["op-pending"] = {"a"};
    std::string Text;
    if (!S.Serialize(Text)) return Fail(Out, "E20_serialize");
    FStateStore R;
    if (!R.Restore(Text)) return Fail(Out, "E20_restore");
    if (R.StateDigest() != S.StateDigest()) return Fail(Out, "E20_digest");
    if (R.Pending.find("op-pending") == R.Pending.end()) return Fail(Out, "E20_pending");
    if (R.Objects.count("a") == 0 || R.Objects.count("a_child") == 0)
        return Fail(Out, "E20_objects");
    return true;
}

bool TestE21(std::string& Out)
{
    FEnergyEventLedger L;
    if (L.CommitEvent("ev-1", "producer1", "q=12.5", 12.5) != EStatus::Ok)
        return Fail(Out, "E21_first");
    if (L.CommitEvent("ev-1", "producer2", "q=12.5", 12.5) != EStatus::Duplicate)
        return Fail(Out, "E21_duplicate");
    if (L.CommitEvent("ev-1", "producer2", "q=99", 99.0) != EStatus::IdemConflict)
        return Fail(Out, "E21_conflict");
    if (!Near(L.TotalJ(), 12.5) || L.Entries.size() != 1) return Fail(Out, "E21_total");
    return true;
}

bool TestE22(std::string& Out)
{
    FPortalClockState P;
    if (P.TryCross("p1", 7, 7, 0, true, true) != EStatus::Ok) return Fail(Out, "E22_first");
    if (P.TryCross("p1", 7, 7, 0, true, true) != EStatus::Duplicate)
        return Fail(Out, "E22_duplicate");
    if (P.TryCross("p2", 7, 7, 1, true, true) != EStatus::InvalidInput)
        return Fail(Out, "E22_cooldown");
    if (P.TryCross("p3", 7, 6, 0, true, true) != EStatus::StaleEpoch)
        return Fail(Out, "E22_stale");
    if (P.TryCross("p4", 7, 7, 0, false, true) != EStatus::RejectedTopology)
        return Fail(Out, "E22_topology");
    if (P.TryCross("p5", 7, 7, 0, true, false) != EStatus::UnsupportedPolicy)
        return Fail(Out, "E22_unsupported");
    if (P.ExternalWorkCount != 1 || P.CrossedSeq.size() != 1)
        return Fail(Out, "E22_once");
    return true;
}

bool TestE23(std::string& Out)
{
    FStateStore S;
    FObject Parent = MakeObj("body-1", "R1", 6.0, 12.0, 600.0, 0.006);
    Parent.AngularMomentumKgM2ps = {0.0, 0.0, 4.0};
    Parent.SpeciesMol["Fe"] = 4.5;
    Parent.SpeciesMol["C"] = 0.5;
    S.AddObject(Parent);
    std::string Err;
    if (S.SplitTopology("body-1", {{"n1", "n2"}, {"n3"}}, Err) != EStatus::Ok)
        return Fail(Out, "E23_split");
    if (S.HasObject("body-1")) return Fail(Out, "E23_parent_removed");
    if (S.Objects.size() != 2) return Fail(Out, "E23_children");
    double Mass = 0.0, H = 0.0, Px = 0.0, Lz = 0.0, Vol = 0.0, Fe = 0.0, C = 0.0;
    std::set<std::string> Ids;
    for (const auto& Kv : S.Objects)
    {
        const FObject& O = Kv.second;
        Ids.insert(O.Id);
        Mass += O.Mass;
        H += O.EnthalpyJ;
        Px += O.MomentumKgMps.X;
        Lz += O.AngularMomentumKgM2ps.Z;
        Vol += O.VolumeM3;
        Fe += O.SpeciesMol.at("Fe");
        C += O.SpeciesMol.at("C");
    }
    if (Ids.size() != 2) return Fail(Out, "E23_ids");
    if (!Near(Mass, 6.0) || !Near(H, 600.0) || !Near(Px, 12.0)
        || !Near(Lz, 4.0) || !Near(Vol, 0.006) || !Near(Fe, 4.5) || !Near(C, 0.5))
        return Fail(Out, "E23_conservation");
    if (S.SplitTopology("body-1", {{"n1"}, {"n2"}}, Err) != EStatus::NotFound)
        return Fail(Out, "E23_duplicate_parent");
    return true;
}

bool TestE24(std::string& Out)
{
    FBudgetQueue Q;
    std::vector<FBudgetEvent> In = {{"a", 2}, {"b", 2}, {"c", 1}};
    std::vector<FBudgetEvent> Committed;
    std::string Token;
    if (Q.RunPhase(In, 1, Committed, Token) != EStatus::Ok) return Fail(Out, "E24_run");
    if (Committed.size() != 1 || Committed[0].Id != "c") return Fail(Out, "E24_committed");
    if (Q.Backlog.size() != 2) return Fail(Out, "E24_backlog");
    std::set<std::string> Ids;
    for (const FBudgetEvent& E : Committed) Ids.insert(E.Id);
    for (const FBudgetEvent& E : Q.Backlog) Ids.insert(E.Id);
    if (Ids.size() != 3 || Ids.count("a") == 0 || Ids.count("b") == 0 || Ids.count("c") == 0)
        return Fail(Out, "E24_multiset");
    if (Token.empty()) return Fail(Out, "E24_token");
    return true;
}
} // namespace

bool RunAllContractTests(std::string& OutFailure)
{
    if (!TestE17(OutFailure)) return false;
    if (!TestE18(OutFailure)) return false;
    if (!TestE19(OutFailure)) return false;
    if (!TestE20(OutFailure)) return false;
    if (!TestE21(OutFailure)) return false;
    if (!TestE22(OutFailure)) return false;
    if (!TestE23(OutFailure)) return false;
    if (!TestE24(OutFailure)) return false;
    OutFailure = "PASS";
    return true;
}
} // namespace CrossSystemRemediation2

#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FR3E17AtomicRejection, "Game.CrossSystem.Native.Remediation2.E17AtomicRejection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FR3E17AtomicRejection::RunTest(const FString&)
{
    std::string Failure;
    if (CrossSystemRemediation2::TestE17(Failure)) return true;
    AddError(UTF8_TO_TCHAR(Failure.c_str()));
    return false;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FR3E18DuplicateStale, "Game.CrossSystem.Native.Remediation2.E18DuplicateStale",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FR3E18DuplicateStale::RunTest(const FString&)
{
    std::string Failure;
    if (CrossSystemRemediation2::TestE18(Failure)) return true;
    AddError(UTF8_TO_TCHAR(Failure.c_str()));
    return false;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FR3E19CrossOwner, "Game.CrossSystem.Native.Remediation2.E19CrossOwner",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FR3E19CrossOwner::RunTest(const FString&)
{
    std::string Failure;
    if (CrossSystemRemediation2::TestE19(Failure)) return true;
    AddError(UTF8_TO_TCHAR(Failure.c_str()));
    return false;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FR3E20SaveReloadCrash, "Game.CrossSystem.Native.Remediation2.E20SaveReloadCrash",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FR3E20SaveReloadCrash::RunTest(const FString&)
{
    std::string Failure;
    if (CrossSystemRemediation2::TestE20(Failure)) return true;
    AddError(UTF8_TO_TCHAR(Failure.c_str()));
    return false;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FR3E21EnergyOnce, "Game.CrossSystem.Native.Remediation2.E21EnergyOnce",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FR3E21EnergyOnce::RunTest(const FString&)
{
    std::string Failure;
    if (CrossSystemRemediation2::TestE21(Failure)) return true;
    AddError(UTF8_TO_TCHAR(Failure.c_str()));
    return false;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FR3E22ClockPortal, "Game.CrossSystem.Native.Remediation2.E22ClockPortal",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FR3E22ClockPortal::RunTest(const FString&)
{
    std::string Failure;
    if (CrossSystemRemediation2::TestE22(Failure)) return true;
    AddError(UTF8_TO_TCHAR(Failure.c_str()));
    return false;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FR3E23TopologySplit, "Game.CrossSystem.Native.Remediation2.E23TopologySplit",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FR3E23TopologySplit::RunTest(const FString&)
{
    std::string Failure;
    if (CrossSystemRemediation2::TestE23(Failure)) return true;
    AddError(UTF8_TO_TCHAR(Failure.c_str()));
    return false;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FR3E24BudgetDeferral, "Game.CrossSystem.Native.Remediation2.E24BudgetDeferral",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FR3E24BudgetDeferral::RunTest(const FString&)
{
    std::string Failure;
    if (CrossSystemRemediation2::TestE24(Failure)) return true;
    AddError(UTF8_TO_TCHAR(Failure.c_str()));
    return false;
}

#endif
