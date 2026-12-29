#include "RuneHybridMaterialModel.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridThermalExchange, "Game.Runes.Physics.Hybrid.ThermalExchange",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridThermalExchange::RunTest(const FString&)
{
    using namespace RuneHybridMaterialModel;
    const FThermalBody A{2, 500, 400}, B{1, 1000, 300};
    FHeatExchange Result;
    EFailure Failure;
    TestTrue(TEXT("heat exchange"), Exchange(A, B, 100, 1, Result, Failure));
    const double ExpectedHeat = 50000 * (1 - FMath::Exp(-.2));
    TestTrue(TEXT("analytic two-reservoir solution"), FMath::Abs(Result.HeatAToBJ - ExpectedHeat) < 1.e-8);
    TestTrue(TEXT("no overshoot"), Result.TemperatureAK >= 350 && Result.TemperatureBK <= 350);
    TestTrue(TEXT("pair energy balance"), FMath::Abs(1000 * (Result.TemperatureAK - 400) +
        1000 * (Result.TemperatureBK - 300)) < 1.e-8);
    FHeatExchange First, Second;
    Exchange(A, B, 100, .5, First, Failure);
    Exchange({2, 500, First.TemperatureAK}, {1, 1000, First.TemperatureBK}, 100, .5, Second, Failure);
    TestTrue(TEXT("substep equivalence"), FMath::Abs(Second.TemperatureAK - Result.TemperatureAK) < 1.e-10);
    const FHeatExchange Previous = Result;
    TestFalse(TEXT("negative conductance rejects"), Exchange(A, B, -1, 1, Result, Failure));
    TestEqual(TEXT("failed output retained"), Result.TemperatureAK, Previous.TemperatureAK);
    double Temperature = 123;
    TestFalse(TEXT("unfunded cooling below zero rejects"), ApplyHeat(A, -500000, Temperature, Failure));
    TestEqual(TEXT("cooling failure retains output"), Temperature, 123.0);
    TestTrue(TEXT("known external heat"), ApplyHeat(A, 1000, Temperature, Failure));
    TestEqual(TEXT("heat capacity response"), Temperature, 401.0);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneHybridResistance, "Game.Runes.Physics.Hybrid.ThermalResistance",
    (EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext) | EAutomationTestFlags::EngineFilter)
bool FRuneHybridResistance::RunTest(const FString&)
{
    using namespace RuneHybridMaterialModel;
    FResistanceProfile Profile;
    double Fraction = 123;
    EFailure Failure;
    TestTrue(TEXT("v1 ambient"), ResistanceFraction(Profile,293.15,Fraction,Failure));
    TestEqual(TEXT("ambient unchanged"), Fraction,1.0);
    TestTrue(TEXT("v1 hot"), ResistanceFraction(Profile,393.15,Fraction,Failure));
    TestEqual(TEXT("authored half resistance"), Fraction,.5);
    TestTrue(TEXT("v1 lower clamp"), ResistanceFraction(Profile,1000,Fraction,Failure));
    TestEqual(TEXT("positive floor"), Fraction,.25);
    TestTrue(TEXT("cooling restores not super-strength"), ResistanceFraction(Profile,0,Fraction,Failure));
    TestEqual(TEXT("maximum one"), Fraction,1.0);
    Profile.Version=2;
    TestFalse(TEXT("unknown version refuses"), ResistanceFraction(Profile,300,Fraction,Failure));
    TestEqual(TEXT("failed output retained"), Fraction,1.0);
    Profile.Version=1; Profile.MinimumFraction=0;
    TestFalse(TEXT("zero resistance refuses"), ResistanceFraction(Profile,300,Fraction,Failure));
    Profile.MinimumFraction=.25; Profile.SofteningPerK=-1;
    TestFalse(TEXT("negative softening refuses"), ResistanceFraction(Profile,300,Fraction,Failure));
    return true;
}
#endif
