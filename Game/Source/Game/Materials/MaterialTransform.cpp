#include "MaterialTransform.h"

namespace
{
    float WoodSustainedTime = 0.f;
}

const TArray<FMaterialTransform>& GetMaterialTransforms()
{
    static const TArray<FMaterialTransform> Transforms = []
    {
        TArray<FMaterialTransform> Result;
        FMaterialTransform Transform;
        Transform.Source = FName(TEXT("Wood"));
        Transform.Product = FName(TEXT("Charcoal"));
        Transform.MinTempK = 573.f;
        Transform.MinSustainedTime = 5.f;
        Result.Add(Transform);

        Transform = FMaterialTransform();
        Transform.Source = FName(TEXT("Stone"));
        Transform.Product = FName(TEXT("Lava"));
        Transform.MinTempK = 1700.f;
        Result.Add(Transform);

        Transform = FMaterialTransform();
        Transform.Source = FName(TEXT("Water"));
        Transform.Product = FName(TEXT("Ice"));
        Transform.MinTempK = 273.15f;
        Result.Add(Transform);

        Transform = FMaterialTransform();
        Transform.Source = FName(TEXT("Iron"));
        Transform.Product = FName(TEXT("Rust"));
        Result.Add(Transform);
        return Result;
    }();
    return Transforms;
}

bool ApplyMaterialTransform(FMaterialProfile& Profile, float DeltaSeconds, float OxidationLevel)
{
    if (Profile.MaterialName == FName(TEXT("Wood")))
    {
        if (Profile.Temperature_K >= 573.f)
            WoodSustainedTime += FMath::Max(DeltaSeconds, 0.f);
        else
            WoodSustainedTime = 0.f;

        if (WoodSustainedTime < 5.f)
            return false;
        Profile.MaterialName = FName(TEXT("Charcoal"));
        Profile.Density_kgm3 *= 0.3f;
        Profile.bIsFlammable = false;
        Profile.Phase = EMaterialPhase::Solid;
        WoodSustainedTime = 0.f;
        return true;
    }

    if (Profile.MaterialName == FName(TEXT("Stone")) && Profile.Temperature_K >= Profile.MeltingPoint_K)
    {
        Profile.MaterialName = FName(TEXT("Lava"));
        Profile.Phase = EMaterialPhase::Liquid;
        return true;
    }

    if (Profile.MaterialName == FName(TEXT("Water")) && Profile.Temperature_K < 273.15f)
    {
        Profile.MaterialName = FName(TEXT("Ice"));
        Profile.Phase = EMaterialPhase::Solid;
        Profile.FractureThreshold = 0.9f;
        return true;
    }

    const float EffectiveOxidation = OxidationLevel >= 0.f ? OxidationLevel : Profile.OxidationLevel;
    if (Profile.MaterialName == FName(TEXT("Iron")) && EffectiveOxidation > 0.8f)
    {
        Profile.MaterialName = FName(TEXT("Rust"));
        Profile.ElectricalConductivity *= 0.2f;
        Profile.OxidationLevel = EffectiveOxidation;
        return true;
    }
    return false;
}
