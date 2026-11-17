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
    TestTrue(TEXT("Contact reacts"), MaterialReactions::ApplyContactReaction(Wood, Air, 500.f, 0.f));
    TestTrue(TEXT("Contact releases heat"), Wood.Temperature_K > Before);
    TestFalse(TEXT("Cold wood does not ignite"), MaterialReactions::TryReact(Wood, Air, 293.f, 0.f, Reaction));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChemOxidationTest, "Game.Physics.Chem.Oxidation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FChemOxidationTest::RunTest(const FString& Parameters)
{
    FMaterialProfile Iron = MakeIronProfile();
    const float Conductivity = Iron.ElectricalConductivity;
    MaterialReactions::ApplyOxidation(Iron, ChemTuning::MetalOxidationTemperatureK, 1.f);
    TestEqual(TEXT("Strict temperature threshold"), Iron.OxidationLevel, 0.f);
    MaterialReactions::ApplyOxidation(Iron, 700.f, 0.5f);
    TestEqual(TEXT("Oxidation step"), Iron.OxidationLevel, ChemTuning::OxidationLevelStep);
    TestTrue(TEXT("Conductivity decreases"), Iron.ElectricalConductivity < Conductivity);
    return true;
}
#endif
