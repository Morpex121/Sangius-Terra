#include "CrossSystemClock.h"
#include "CrossSystemFields.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace CrossSystemCoupling
{
bool CheckFieldWork()
{
    EStatus Status = EStatus::Ok;
    if (CmToM(250, Status) != 2.5 || Status != EStatus::Ok) return false;
    MToCm(std::numeric_limits<double>::max(), Status);
    if (Status != EStatus::NonFinite) return false;
    FFieldRegistry Registry(5);
    FFieldSampleDesc Desc;
    Desc.FieldId = "gravity";
    Desc.Kind = EFieldKind::Gravity;
    Desc.Units = "m/s2";
    Desc.Value = 2;
    Desc.Generation = 5;
    Desc.TEndS = 2;
    Desc.ValidMax = {3,3,3};
    if (Registry.Register(Desc) != EStatus::Ok) return false;
    const FVec3d Point{CmToM(250, Status),0,0};
    if (Registry.Sample("gravity",Point,1,4).Status != EStatus::StaleGeneration ||
        Registry.Sample("gravity",Point,3,5).bValid) return false;
    Desc.FieldId = "heat";
    Desc.Kind = EFieldKind::Thermal;
    Desc.Units = "K";
    if (Registry.Register(Desc) != EStatus::Ok) return false;
    double Total = -1;
    if (Registry.Superpose({"gravity","heat"},Point,1,5,Total) != EStatus::InvalidInput ||
        Registry.Superpose({"gravity","gravity"},Point,1,5,Total) != EStatus::InvalidInput || Total != -1) return false;
    const auto Sample = Registry.Sample("gravity",Point,1,5);
    if (!Sample.bValid || Sample.Value != 2) return false;
    FClockScheduler Clock;
    FEnergyLedger Ledger;
    if (Clock.AddDomain("active",1) != EStatus::Ok || Clock.AddDomain("paused",0) != EStatus::Ok) return false;
    Clock.PairRate("active","paused",EPairClockPolicy::Invalid,Status);
    if (Status != EStatus::UnknownPolicy) return false;
    // 2 kg, uniform acceleration over a prescribed 0.25 m displacement.
    const double WorkJ = 2.0 * Sample.Value * CmToM(25, Status);
    if (Clock.Step(0.01,Ledger,WorkJ) != EStatus::Ok || Clock.Seq != 1 ||
        Clock.LocalTimeS.at("paused") != 0 || Clock.LocalTimeS.at("active") != 0.01 ||
        Ledger.Entries.size() != 1 || !Ledger.Closes(1.0)) return false;
    if (Clock.Step(-1,Ledger,WorkJ) == EStatus::Ok || Clock.Seq != 1 || Ledger.Entries.size()!=1) return false;
    Ledger.AddNumericalResidual(0.5,"num");
    Ledger.AddUnresolvedEnergy(2.0,"unknown");
    return !Ledger.Closes(1.0) && Ledger.Closes(3.5) && Ledger.ExternalWorkJ==1.0;
}
}
#if defined(R3_PORTABLE_CHECK)
int main(){return CrossSystemCoupling::CheckFieldWork() ? 0 : 1;}
#else
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FR3FieldWork, "Game.CrossSystem.Native.FieldWork",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FR3FieldWork::RunTest(const FString&)
{
    return TestTrue(TEXT("SI field work and stopped clocks"), CrossSystemCoupling::CheckFieldWork());
}
#endif
#endif
