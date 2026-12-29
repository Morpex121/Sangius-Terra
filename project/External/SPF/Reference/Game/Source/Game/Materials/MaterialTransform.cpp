#include "MaterialTransform.h"

// F2b (LOG-17): процесс-глобальный SustainedSeconds удалён — прогресс хранится
// per-body в FMaterialProfile::TransformProgressSeconds (изоляция тел).
// Определения реакций ниже immutable (static const); мутации продукта берутся
// из данных определения (Product*Scale/Threshold), а не хардкодятся в применении.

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
        Transform.Effect = EMaterialTransformEffect::CharToCharcoal;
        Transform.ProductDensityScale = 0.3f;
        Result.Add(Transform);

        Transform = FMaterialTransform();
        Transform.Source = FName(TEXT("Stone"));
        Transform.Product = FName(TEXT("Lava"));
        Transform.MinTempK = 1700.f;
        Transform.Effect = EMaterialTransformEffect::MeltToLava;
        Result.Add(Transform);

        Transform = FMaterialTransform();
        Transform.Source = FName(TEXT("Water"));
        Transform.Product = FName(TEXT("Ice"));
        Transform.MinTempK = 273.15f;
        Transform.bBelowThreshold = true;
        Transform.Effect = EMaterialTransformEffect::FreezeToIce;
        Transform.ProductFractureThreshold = 0.9f;
        Result.Add(Transform);

        Transform = FMaterialTransform();
        Transform.Source = FName(TEXT("Iron"));
        Transform.Product = FName(TEXT("Rust"));
        Transform.Effect = EMaterialTransformEffect::OxidizeToRust;
        Transform.ProductConductivityScale = 0.2f;
        Result.Add(Transform);
        return Result;
    }();
    return Transforms;
}

bool ApplyMaterialTransform(FMaterialProfile& Profile, float DeltaSeconds, float OxidationLevel)
{
    const float EffectiveOxidation = OxidationLevel >= 0.f ? OxidationLevel : Profile.OxidationLevel;

    for (const FMaterialTransform& Transform : GetMaterialTransforms())
    {
        if (Profile.MaterialName != Transform.Source) continue;

        // Применимость определяется типизированными способностями профиля,
        // а не только строкой таблицы.
        switch (Transform.Effect)
        {
        case EMaterialTransformEffect::CharToCharcoal:
            if (!Profile.bCharsWhenHeated) return false;
            break;
        case EMaterialTransformEffect::FreezeToIce:
            if (!Profile.bIsFreezable) return false;
            break;
        case EMaterialTransformEffect::OxidizeToRust:
            if (!Profile.bCanOxidize || EffectiveOxidation <= 0.8f) return false;
            break;
        default:
            break;
        }

        const bool bThresholdOk = Transform.bBelowThreshold
            ? Profile.Temperature_K < Transform.MinTempK
            : Profile.Temperature_K >= Transform.MinTempK;
        if (!bThresholdOk)
        {
            // Сброс per-body прогресса: условия не выполняются у ЭТОГО тела.
            Profile.TransformProgressSeconds = 0.f;
            return false;
        }

        if (Transform.MinSustainedTime > 0.f)
        {
            Profile.TransformProgressSeconds += FMath::Max(DeltaSeconds, 0.f);
            if (Profile.TransformProgressSeconds < Transform.MinSustainedTime) return false;
        }
        Profile.TransformProgressSeconds = 0.f;

        // Продукт применяется из immutable определения реакции (данные),
        // per-body состояние меняется только здесь.
        Profile.MaterialName = Transform.Product;
        Profile.Density_kgm3 *= Transform.ProductDensityScale;
        Profile.ElectricalConductivity *= Transform.ProductConductivityScale;
        if (Transform.ProductFractureThreshold >= 0.f)
        {
            Profile.FractureThreshold = Transform.ProductFractureThreshold;
        }
        switch (Transform.Effect)
        {
        case EMaterialTransformEffect::CharToCharcoal:
            Profile.bIsFlammable = false;
            Profile.Phase = EMaterialPhase::Solid;
            break;
        case EMaterialTransformEffect::MeltToLava:
            Profile.Phase = EMaterialPhase::Liquid;
            break;
        case EMaterialTransformEffect::FreezeToIce:
            Profile.Phase = EMaterialPhase::Solid;
            break;
        case EMaterialTransformEffect::OxidizeToRust:
            Profile.OxidationLevel = EffectiveOxidation;
            break;
        default:
            break;
        }
        return true;
    }
    return false;
}
