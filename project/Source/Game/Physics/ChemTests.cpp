#include "MaterialReactions.h"
#include "ChemTuning.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChemContactTest, "Game.Physics.Chem.ContactCombustion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FChemContactTest::RunTest(const FString& Parameters)
{
    FMaterialProfile Wood = MakeWoodProfile();
    FMaterialProfile Air;
    Air.MaterialName = TEXT("Air");
    Air.Phase = EMaterialPhase::Gas;
    FMaterialReaction Reaction;
    TestTrue(TEXT("Three reactions"), MaterialReactions::GetTable().Num() >= 3);
    TestTrue(TEXT("Wood ignites"), MaterialReactions::TryReact(Wood, Air, 500.f, 0.f, Reaction));
    TestTrue(TEXT("Exothermic"), Reaction.bIsExothermic);
    const float Before = Wood.Temperature_K;
    // LOG-17: fixed-step reaction-path dt; на 500 K k*dt > 1 -> одно событие.
    TestTrue(TEXT("Contact reacts"), MaterialReactions::ApplyContactReaction(Wood, Air, 500.f, 0.f,
        1.f, 1.f, ChemTuning::ReactionAnchorStepSeconds));
    TestTrue(TEXT("Contact releases heat"), Wood.Temperature_K > Before);
    TestFalse(TEXT("Cold wood does not ignite"), MaterialReactions::TryReact(Wood, Air, 293.f, 0.f, Reaction));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChemOxidationTest, "Game.Physics.Chem.Oxidation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FChemOxidationTest::RunTest(const FString& Parameters)
{
    // LOG-17/Arrhenius rebalance: уровень = k(T)*dt, k = A*exp(-Ea/(R*T)).
    // Якорь: k(600 K) = OxidationLevelStep / fixed-step = 0.06 1/s.
    FMaterialProfile Iron = MakeIronProfile();
    const float Conductivity = Iron.ElectricalConductivity;
    const float Dt = ChemTuning::ReactionAnchorStepSeconds;
    MaterialReactions::ApplyOxidation(Iron, ChemTuning::MetalOxidationTemperatureK, 1.f, Dt);
    TestEqual(TEXT("Strict temperature threshold"), Iron.OxidationLevel, 0.f);
    const float AnchorRate = ChemTuning::ArrheniusRate(ChemTuning::OxidationPreExponential_PerSecond,
        ChemTuning::OxidationActivationEnergy_Jmol, ChemTuning::MetalOxidationTemperatureK);
    TestTrue(TEXT("A calibrated: k(T anchor) equals legacy step/dt"),
        FMath::IsNearlyEqual(AnchorRate, ChemTuning::OxidationAnchorRate_PerSecond, 1e-4f));
    const float ExpectedRate700 = ChemTuning::ArrheniusRate(ChemTuning::OxidationPreExponential_PerSecond,
        ChemTuning::OxidationActivationEnergy_Jmol, 700.f);
    MaterialReactions::ApplyOxidation(Iron, 700.f, 0.5f, Dt);
    TestTrue(TEXT("Oxidation follows Arrhenius rate times dt"),
        FMath::IsNearlyEqual(Iron.OxidationLevel, ExpectedRate700 * Dt, 1e-5f));
    TestTrue(TEXT("Hotter than anchor oxidizes faster than legacy step"),
        Iron.OxidationLevel > ChemTuning::OxidationLevelStep);
    TestTrue(TEXT("Conductivity decreases"), Iron.ElectricalConductivity < Conductivity);
    return true;
}
#endif
