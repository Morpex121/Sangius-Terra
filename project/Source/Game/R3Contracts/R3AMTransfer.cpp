#include "Remediation2Contracts.h"
#include "AM/AMNumericalCore.h"
#if WITH_DEV_AUTOMATION_TESTS
#include <limits>

namespace CrossSystemRemediation2
{
bool CheckAMTransfer()
{
    using AmNumerical::SumNeumaier;
    if (AmNumerical::RecommendedPrecision(AmNumerical::EQuantity::EnergyLedger) != AmNumerical::EPrecision::FP64)
        return false;
    FStateStore S;
    FObject Source;
    Source.Id = "hot";
    Source.Owner = "matter";
    Source.Mass = 8;
    Source.EnthalpyJ = 16000;
    Source.MomentumKgMps.X = 12;
    Source.AngularMomentumKgM2ps.Z = 20;
    Source.VolumeM3 = 0.008;
    Source.SpeciesMol["Cu"] = 120;
    S.AddObject(Source);
    FObject Target;
    Target.Id = "cold";
    Target.Owner = "world";
    Target.Mass = 2;
    Target.EnthalpyJ = 100;
    Target.VolumeM3 = 0.002;
    S.AddObject(Target);
    FProposal P;
    P.OpId = "transfer1";
    P.IdemKey = "id1";
    P.Transfers = {{"hot","matter","world","cold",0.25,0.0}};
    auto Reject = [](FStateStore Store, const FProposal& Request, EStatus Expected) {
        const auto Before = Store.CanonicalState();
        return Store.Execute(Request).Code == Expected && Before == Store.CanonicalState() &&
            Store.IdemResult.empty() && Store.IdemSig.empty();
    };
    auto Bad = P;
    Bad.Transfers[0].ToOwner = "third";
    if (!Reject(S, Bad, EStatus::OwnerConflict)) return false;
    Bad = P;
    Bad.Transfers.push_back({"cold","world","matter","other",0.5,0.0});
    if (!Reject(S, Bad, EStatus::DuplicateObject)) return false;
    FStateStore Overflow = S;
    Overflow.Objects.at("hot").EnthalpyJ = std::numeric_limits<double>::max();
    Overflow.Objects.at("cold").EnthalpyJ = std::numeric_limits<double>::max();
    if (!Reject(Overflow, P, EStatus::InvalidInput)) return false;
    Overflow = S;
    Overflow.Seq = UINT64_MAX;
    if (!Reject(Overflow, P, EStatus::InvalidInput)) return false;
    Overflow = S;
    Overflow.Pending[P.OpId] = {"reserved"};
    if (!Reject(Overflow, P, EStatus::InvalidInput)) return false;
    if (S.Execute(P).Code != EStatus::Ok) return false;
    const auto& A = S.Objects.at("hot");
    const auto& B = S.Objects.at("cold");
    const double Energy[] = {A.EnthalpyJ, B.EnthalpyJ, -16100};
    const double Mass[] = {A.Mass, B.Mass, -10};
    if (SumNeumaier(Energy, 3) != 0 || SumNeumaier(Mass, 3) != 0 ||
        B.Mass != 4 || B.EnthalpyJ != 4100 || B.SpeciesMol.at("Cu") != 30 ||
        B.MomentumKgMps.X != 3 || B.AngularMomentumKgM2ps.Z != 5 || B.VolumeM3 != 0.004) return false;
    std::string Snapshot;
    FStateStore Loaded;
    if (!S.Serialize(Snapshot) || !Loaded.Restore(Snapshot)) return false;
    auto Replay = Loaded.Execute(P);
    Bad = P;
    Bad.Transfers[0].Fraction = 0.5;
    return Replay.Code == EStatus::Ok && Replay.bReplayed &&
        Loaded.Execute(Bad).Code == EStatus::IdemConflict &&
        !Loaded.Restore(Snapshot.substr(0, Snapshot.find("JOUR"))) &&
        Loaded.CanonicalState() == S.CanonicalState() && Loaded.Journal.size() == 1;
}
}
#if defined(R3_PORTABLE_CHECK)
int main()
{
    std::string Failure;
    return CrossSystemRemediation2::CheckAMTransfer() ? 0 : 1;
}
#else
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FR3AMTransfer, "Game.CrossSystem.Native.AMTransfer",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FR3AMTransfer::RunTest(const FString&)
{
    return TestTrue(TEXT("Ownership, alias, overflow, SI residuals and cold replay"),
        CrossSystemRemediation2::CheckAMTransfer());
}
#endif
#endif
