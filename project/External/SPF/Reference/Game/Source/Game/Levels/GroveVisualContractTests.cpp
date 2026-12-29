#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Data/MaterialVisualResolver.h"
#include "Materials/Material.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstance.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSTGroveVisualContract, "Game.Levels.GroveVisualContract",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSTGroveVisualContract::RunTest(const FString& Parameters)
{
    // A catalog reimport must not silently erase the authored grove surfaces.
    struct FSurface { const TCHAR* Id; const TCHAR* Family; };
    const FSurface Cases[] = {
        {TEXT("Acacia"),TEXT("Bark")}, {TEXT("Leafcrown"),TEXT("Canopy")},
        {TEXT("Granite"),TEXT("Mineral")}, {TEXT("Basalt"),TEXT("Mineral")},
        {TEXT("Copper"),TEXT("Mineral")}, {TEXT("Loam"),TEXT("Meadow")},
        {TEXT("LakeShard"),TEXT("Frost")}
    };
    for (const FSurface& Entry : Cases)
    {
        const FString Id(Entry.Id);
        const FString Path = FString::Printf(TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_%s.MI_ST_%s"), *Id, *Id);
        auto* MI = LoadObject<UMaterialInstance>(nullptr, *Path);
        if (!TestNotNull(*Id,MI)) { return false; }
        if (Id != TEXT("LakeShard"))
        {
            TestTrue(*(Id + TEXT(" resolved through catalog")), UMaterialVisualResolver::Get().GetVisualMaterial(FName(Entry.Id)) == MI);
        }
        auto* Master = MI->GetMaterial();
        if (!TestNotNull(TEXT("surface master"), Master)) { return false; }
        TestEqual(*(Id + TEXT(" master")), Master->GetName(), FString(TEXT("M_ST_Grove")) + Entry.Family);
        TestTrue(*(Id + TEXT(" opaque")), MI->GetBlendMode()==BLEND_Opaque);
        FLinearColor Color;
        float Value = 0.f;
        for (const TCHAR* Key : {TEXT("Tint"), TEXT("EmissiveColor")})
        {
            TestTrue(*(Id + TEXT(" ") + Key), MI->GetVectorParameterValue(FMaterialParameterInfo(FName(Key)),Color));
        }
        for (const TCHAR* Key : {TEXT("Roughness"), TEXT("Metallic"), TEXT("EmissiveStrength")})
        {
            TestTrue(*(Id + TEXT(" ") + Key), MI->GetScalarParameterValue(FMaterialParameterInfo(FName(Key)),Value)
                && FMath::IsFinite(Value));
        }
    }
    return true;
}
#endif
