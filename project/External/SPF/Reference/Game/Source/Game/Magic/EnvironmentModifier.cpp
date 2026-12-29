#include "EnvironmentModifier.h"
#include "Runes/RuneTypes.h"

float UEnvironmentModifier::GetEnvironmentModifier(const FFieldState& Field, const FMaterialProfile& Material, const FVector& Location) const
{
    (void)Location;
    float Modifier = 1.0f;
    const bool bWet = Material.MaterialName == FName(TEXT("Water"));

    if (Material.ElectricalConductivity > 0.4f) Modifier *= 1.5f;
    if (Material.MaterialName == FName(TEXT("Wood"))) Modifier *= 0.5f;
    if (Material.bIsFlammable && Field.Temperature > 600.0f) Modifier *= 2.0f;
    if (Material.bIsMagnetic) Modifier *= 1.5f;
    if (Field.Temperature > 600.0f) Modifier *= 1.3f;
    if (Field.Temperature < 273.0f) Modifier *= 2.0f;
    Modifier *= 1.0f + FMath::Abs(Field.Gravity.Z) / 20.0f;
    // MagicBackground belongs to FEnvironmentState and is unavailable in this required API.
    if (bWet) Modifier *= 1.5f;
    return Modifier;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMagicEnvironmentModifierTest, "Game.Magic.EnvModifier", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMagicEnvironmentModifierTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    UEnvironmentModifier* Calculator = NewObject<UEnvironmentModifier>();
    FFieldState Field;
    Field.Temperature = 293.15f;
    FMaterialProfile Iron = MakeIronProfile();
    FMaterialProfile Water = MakeWaterProfile();
    Water.MaterialName = FName(TEXT("Water"));
    FMaterialProfile WetIron = Iron;
    WetIron.MaterialName = FName(TEXT("Water"));
    const float LightningIronWater = Calculator->GetEnvironmentModifier(Field, WetIron, FVector::ZeroVector);
    FMaterialProfile Wood = MakeWoodProfile();
    Field.Temperature = 293.15f;
    const float LightningWoodDry = Calculator->GetEnvironmentModifier(Field, Wood, FVector::ZeroVector);
    TestTrue(TEXT("Lightning modifier on conductive iron in water exceeds dry wood"), LightningIronWater > LightningWoodDry);
    return true;
}
#endif
