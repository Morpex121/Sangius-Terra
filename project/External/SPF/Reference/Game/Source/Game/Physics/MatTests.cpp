#include "Materials/MaterialProfile.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMatProfileTest, "Game.Physics.Mat.ProfileFactories", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMatProfileTest::RunTest(const FString& Parameters)
{
    const FMaterialProfile Iron = MakeIronProfile();
    TestTrue(TEXT("Iron is magnetic"), Iron.bIsMagnetic);
    TestTrue(TEXT("Iron conducts"), Iron.ElectricalConductivity > 0.4f);
    TestTrue(TEXT("Wood is flammable"), MakeWoodProfile().bIsFlammable);
    TestTrue(TEXT("Copper conducts"), MakeCopperProfile().ElectricalConductivity > 0.4f);
    return true;
}
#endif
