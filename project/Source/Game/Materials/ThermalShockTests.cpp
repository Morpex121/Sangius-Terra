// D2 (I): термошок от градиента, CANON §5/§7, PLAY1 п.7. σ = E·α·ΔT (СИ)
// против tensile_strength (растяжение), НЕ strength (сжатие). Гранит CANON:
// E=50 ГПа, α=8e-6, ΔT=100 К -> 40 МПа > 15.78 -> ломает; ΔT=10 К -> держит.
// Узлы поверхность/ядро — часть D2. Unity: namespace ThermalShockI, без using.
// Data-level: мир не создаётся, проверки прямыми вызовами (MaterialEnthalpyTests).

#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Data/MaterialData.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace ThermalShockI
{
    // SI E/α/tensile читаются из ассета: строка Granite materials.csv ->
    // UMaterialData::ImportFromRow -> ToProfile (экспорт F2a). Сжатие остаётся
    // в ассете (CompressiveStrength) — профиль его не несёт, сверяем отдельно.
    FMaterialProfile LoadGraniteProfile(FString& OutError, float& OutCompressiveMPa)
    {
        OutCompressiveMPa = 0.f;
        const FString Path = FPaths::ProjectDir() / TEXT("docs/data/materials.csv");
        FString Content;
        if (!FFileHelper::LoadFileToString(Content, *Path))
        {
            OutError = FString::Printf(TEXT("cannot read %s"), *Path);
            return FMaterialProfile();
        }
        TArray<FString> Lines;
        Content.ParseIntoArrayLines(Lines, true);
        if (Lines.Num() < 2)
        {
            OutError = TEXT("materials.csv has no data rows");
            return FMaterialProfile();
        }
        TArray<FString> Header;
        Lines[0].ParseIntoArray(Header, TEXT(","), false);
        for (int32 i = 1; i < Lines.Num(); ++i)
        {
            if (!Lines[i].StartsWith(TEXT("Granite,")))
            {
                continue;
            }
            TArray<FString> Cells;
            Lines[i].ParseIntoArray(Cells, TEXT(","), false);
            if (Cells.Num() != Header.Num())
            {
                OutError = TEXT("Granite row cell count mismatch");
                return FMaterialProfile();
            }
            TMap<FString, FString> Row;
            for (int32 c = 0; c < Header.Num(); ++c)
            {
                Row.Add(Header[c], Cells[c]);
            }
            UMaterialData* Asset = NewObject<UMaterialData>(GetTransientPackage());
            if (!UMaterialData::ImportFromRow(Asset, Row))
            {
                OutError = TEXT("Granite ImportFromRow failed");
                return FMaterialProfile();
            }
            OutCompressiveMPa = Asset->CompressiveStrength;
            return Asset->ToProfile();
        }
        OutError = TEXT("Granite row not found in materials.csv");
        return FMaterialProfile();
    }

    UMaterialStateComponent* MakeBody(const FMaterialProfile& Profile)
    {
        UMaterialStateComponent* Body = NewObject<UMaterialStateComponent>();
        Body->Profile = Profile;
        return Body;
    }

    // Канонический гранит §7: E=50 ГПа, α=8e-6 1/К, tensile=15.78 МПа.
    FMaterialProfile MakeCanonGranite()
    {
        FMaterialProfile P = MakeStoneProfile();
        P.MaterialName = FName(TEXT("Granite"));
        P.YoungModulus_GPa = 50.f;
        P.ThermalExpansion_1perK = 8.0e-6f;
        P.TensileStrength_MPa = 15.78f;
        return P;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMaterialThermalShockTest, "Game.Materials.ThermalShock",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FMaterialThermalShockTest::RunTest(const FString&)
{
    // (а) Гранит CANON, ΔT=100 К: σ = 50e9·8e-6·100 = 40 МПа > 15.78 -> ломает.
    UMaterialStateComponent* Hot = ThermalShockI::MakeBody(ThermalShockI::MakeCanonGranite());
    Hot->SurfaceTemperatureK = 393.15f;
    Hot->CoreTemperatureK = 293.15f;
    TestTrue(TEXT("gradient is 100 K"), FMath::IsNearlyEqual(Hot->GetThermalGradientK(), 100.f, 0.01f));
    TestTrue(TEXT("sigma = E*alpha*dT = 40 MPa"),
        FMath::IsNearlyEqual(Hot->GetThermalShockStressPa(), 40.0e6f, 0.2e6f));
    TestTrue(TEXT("40 MPa > tensile 15.78 MPa -> fracture"), Hot->EvaluateThermalShock());
    TestTrue(TEXT("bThermalShock set"), Hot->bThermalShock);

    // (б) Малый градиент ΔT=10 К: σ=4 МПа < 15.78 -> НЕ ломает.
    Hot->SurfaceTemperatureK = 303.15f;
    TestTrue(TEXT("sigma = 4 MPa at dT=10 K"),
        FMath::IsNearlyEqual(Hot->GetThermalShockStressPa(), 4.0e6f, 0.02e6f));
    TestFalse(TEXT("4 MPa < tensile 15.78 MPa -> holds"), Hot->EvaluateThermalShock());
    TestFalse(TEXT("bThermalShock cleared"), Hot->bThermalShock);

    // (в) SI из ассета + сравнение против tensile, НЕ strength (сжатие 150 МПа).
    FString LoadError;
    float CompressiveMPa = 0.f;
    const FMaterialProfile AssetGranite = ThermalShockI::LoadGraniteProfile(LoadError, CompressiveMPa);
    if (!LoadError.IsEmpty())
    {
        AddError(LoadError);
        return false;
    }
    TestTrue(TEXT("asset young_modulus exported (GPa > 0)"), AssetGranite.YoungModulus_GPa > 0.f);
    TestTrue(TEXT("asset thermal_expansion exported (1/K > 0)"), AssetGranite.ThermalExpansion_1perK > 0.f);
    TestTrue(TEXT("asset tensile_strength = 15.78 MPa"),
        FMath::IsNearlyEqual(AssetGranite.TensileStrength_MPa, 15.78f, 0.01f));
    TestTrue(TEXT("asset strength (compression) = 150 MPa"),
        FMath::IsNearlyEqual(CompressiveMPa, 150.f, 0.01f));

    UMaterialStateComponent* AssetBody = ThermalShockI::MakeBody(AssetGranite);
    AssetBody->SurfaceTemperatureK = 393.15f;
    AssetBody->CoreTemperatureK = 293.15f;
    const float AssetStress = AssetBody->GetThermalShockStressPa();
    TestTrue(TEXT("asset granite dT=100: sigma above tensile"),
        AssetStress > AssetGranite.GetTensileStrengthPa());
    TestTrue(TEXT("asset granite sigma below compression -> tensile governs, not strength"),
        AssetStress < CompressiveMPa * 1.0e6f);
    TestTrue(TEXT("asset granite dT=100 fractures"), AssetBody->EvaluateThermalShock());
    AssetBody->SurfaceTemperatureK = 303.15f;
    TestFalse(TEXT("asset granite dT=10 holds"), AssetBody->EvaluateThermalShock());

    // tensile << strength: 4 МПа > tensile 2 МПа -> ломает (сжатие 150 МПа ни при чём).
    FMaterialProfile WeakTensile = ThermalShockI::MakeCanonGranite();
    WeakTensile.TensileStrength_MPa = 2.f;
    UMaterialStateComponent* Weak = ThermalShockI::MakeBody(WeakTensile);
    Weak->SurfaceTemperatureK = 303.15f;
    Weak->CoreTemperatureK = 293.15f;
    TestTrue(TEXT("4 MPa > tensile 2 MPa -> fracture despite high compression"),
        Weak->EvaluateThermalShock());

    // Нулевой tensile (CANON §5: ассет может нести нули) решения не даёт.
    FMaterialProfile NoTensile = ThermalShockI::MakeCanonGranite();
    NoTensile.TensileStrength_MPa = 0.f;
    UMaterialStateComponent* Unknown = ThermalShockI::MakeBody(NoTensile);
    Unknown->SurfaceTemperatureK = 393.15f;
    Unknown->CoreTemperatureK = 293.15f;
    TestFalse(TEXT("zero tensile data -> no fracture decision"), Unknown->EvaluateThermalShock());

    // (г) Два узла существуют: старт из bulk, градиент = |Surface - Core|,
    // поверхность быстрая, ядро медленное (kth), релаксация снимает термошок.
    UMaterialStateComponent* Nodes = ThermalShockI::MakeBody(ThermalShockI::MakeCanonGranite());
    Nodes->UpdateThermalNodes(0.25f);
    TestTrue(TEXT("surface node initializes from bulk"),
        FMath::IsNearlyEqual(Nodes->SurfaceTemperatureK, Nodes->Profile.Temperature_K, 0.01f));
    TestTrue(TEXT("core node initializes from bulk"),
        FMath::IsNearlyEqual(Nodes->CoreTemperatureK, Nodes->Profile.Temperature_K, 0.01f));
    TestTrue(TEXT("no gradient at equilibrium"), Nodes->GetThermalGradientK() < 0.01f);
    TestFalse(TEXT("no shock at equilibrium"), Nodes->bThermalShock);

    // Bulk скачком +100 К (контактное тепло): поверхность догоняет за тик, ядро отстаёт.
    Nodes->Profile.Temperature_K += 100.f;
    Nodes->UpdateThermalNodes(0.25f);
    TestTrue(TEXT("surface outruns core after heat pulse"),
        Nodes->SurfaceTemperatureK > Nodes->CoreTemperatureK + 50.f);
    TestTrue(TEXT("gradient computed from the two nodes"),
        FMath::IsNearlyEqual(Nodes->GetThermalGradientK(),
            Nodes->SurfaceTemperatureK - Nodes->CoreTemperatureK, 0.01f));
    TestTrue(TEXT("dynamic gradient fractures granite"), Nodes->bThermalShock);

    // Ядро с высокой kth (железо) догоняет быстрее гранитового за тот же тик.
    UMaterialStateComponent* Iron = ThermalShockI::MakeBody(MakeIronProfile());
    Iron->UpdateThermalNodes(0.25f);
    Iron->Profile.Temperature_K += 100.f;
    Iron->UpdateThermalNodes(0.25f);
    const float IronCoreRise = Iron->CoreTemperatureK - 293.f;
    const float GraniteCoreRise = Nodes->CoreTemperatureK - 293.f;
    TestTrue(TEXT("core lag is conductivity-driven: iron core catches up faster"),
        IronCoreRise > GraniteCoreRise);

    // Долгая релаксация: градиент и термошок уходят.
    Nodes->UpdateThermalNodes(1.0e6f);
    TestTrue(TEXT("core equilibrates with surface"), Nodes->GetThermalGradientK() < 0.1f);
    TestFalse(TEXT("shock clears at equilibrium"), Nodes->bThermalShock);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS