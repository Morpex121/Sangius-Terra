#include "MaterialData.h"
#include "UObject/EnumProperty.h"

namespace
{
    template <typename T>
    bool ParseEnum(const FString& Value, T& Out)
    {
        if (Value.IsEmpty())
        {
            return false;
        }
        const UEnum* Enum = StaticEnum<T>();
        const int64 Index = Enum ? Enum->GetValueByNameString(Value) : INDEX_NONE;
        if (Index == INDEX_NONE)
        {
            return false;
        }
        Out = static_cast<T>(Index);
        return true;
    }

    float Number(const TMap<FString, FString>& Row, const TCHAR* Key)
    {
        const FString* Value = Row.Find(Key);
        return Value && !Value->IsEmpty() ? FCString::Atof(**Value) : 0.0f;
    }

    bool HasFlag(const FString& Flags, const TCHAR* Flag)
    {
        TArray<FString> Parts;
        Flags.ParseIntoArray(Parts, TEXT("|"), true);
        return Parts.Contains(Flag);
    }
}

FMaterialProfile UMaterialData::ToProfile() const
{
    FMaterialProfile Profile;
    Profile.MaterialName = MaterialId.IsNone() ? StaticEnum<EMaterialType>()->GetNameByValue(static_cast<int64>(PhysicalType)) : MaterialId;
    Profile.CatalogOriginId=Profile.MaterialName;
    Profile.CatalogPhysicalType=PhysicalType;
    Profile.Density_kgm3 = Density;
    Profile.HeatCapacity_JkgK = HeatCapacity;
    Profile.ThermalConductivity_WmK = ThermalConductivity;
    Profile.Emissivity = Emissivity;
    Profile.MeltingPoint_K = MeltingPoint;
    Profile.BoilingPoint_K = BoilingPoint;
    // Fallback на дефолты профиля — без сравнения имён материалов.
    const FMaterialProfile Defaults;
    Profile.SpecificHeatSolid_JkgK = SpecificHeatSolid > 0.f ? SpecificHeatSolid : Defaults.SpecificHeatSolid_JkgK;
    Profile.SpecificHeatLiquid_JkgK = SpecificHeatLiquid > 0.f ? SpecificHeatLiquid : Defaults.SpecificHeatLiquid_JkgK;
    Profile.SpecificHeatGas_JPerKgK = SpecificHeatGas > 0.f ? SpecificHeatGas : Defaults.SpecificHeatGas_JPerKgK;
    Profile.LatentHeatFusion_JPerKg = LatentHeatFusion > 0.f ? LatentHeatFusion : Defaults.LatentHeatFusion_JPerKg;
    Profile.LatentHeatVaporization_JPerKg = LatentHeatVaporization > 0.f ? LatentHeatVaporization : Defaults.LatentHeatVaporization_JPerKg;
    Profile.ElectricalConductivity = ElectricalConductivity;
    Profile.DielectricStrength = DielectricStrength;
    Profile.YoungModulus_GPa = YoungModulus;
    Profile.Plasticity = Plasticity;
    Profile.ThermalExpansion_1perK = ThermalExpansion;
    // F2a (для D2): porosity/tensile_strength импортировались, но не экспортировались
    // в профиль среды. YoungModulus/ThermalExpansion экспортируются выше.
    Profile.Porosity = Porosity;
    Profile.TensileStrength_MPa = TensileStrength;
    // F2b (LOG-17): Ea реакции из CSV; 0 остаётся 0 — runtime-fallback на
    // дефолт реакции в ChemTuning (пиролиз/окисление).
    Profile.ActivationEnergy_Jmol = ActivationEnergy;
    Profile.bDecomposesInsteadOfMelting = bDecomposesInsteadOfMelting;
    Profile.bIsFlammable = bIsFlammable;
    Profile.bIsMagnetic = bIsMagnetic;
    Profile.bCanOxidize = bCanOxidize;
    Profile.bCharsWhenHeated = bCharsWhenHeated;
    Profile.bCracksWhenFrozen = bCracksWhenFrozen;
    Profile.bIsFreezable = bIsFreezable;
    Profile.MagicalConductivity = MagicalConductivity;
    Profile.BrittlenessResponse = BrittlenessResponse;
    // Фаза должна быть согласована с температурой и точками переходов сразу при
    // импорте: дефолтный Solid иначе числит воду/лёд твёрдыми до первого delta.
    if (Profile.bDecomposesInsteadOfMelting && Profile.MeltingPoint_K > SMALL_NUMBER)
    {
        // D5/DATA-2: органика не плавится — выше точки разложения газовая фаза
        // (пиролиз), Liquid запрещён.
        Profile.Phase = Profile.Temperature_K >= Profile.MeltingPoint_K
            ? EMaterialPhase::Gas : EMaterialPhase::Solid;
    }
    else
    {
        const bool bCanBoil = Profile.BoilingPoint_K > SMALL_NUMBER;
        const bool bCanMelt = Profile.MeltingPoint_K > SMALL_NUMBER;
        Profile.Phase = (bCanBoil && Profile.Temperature_K >= Profile.BoilingPoint_K) ? EMaterialPhase::Gas
            : ((bCanMelt && Profile.Temperature_K >= Profile.MeltingPoint_K) ? EMaterialPhase::Liquid : EMaterialPhase::Solid);
    }
    return Profile;
}

float UMaterialData::GetAffinity(EElement School) const
{
    const float* Value = Affinity.Find(School);
    return Value ? *Value : 1.0f;
}

bool UMaterialData::ImportFromRow(UMaterialData* Asset, const TMap<FString, FString>& Row)
{
    if (!Asset)
    {
        return false;
    }

    const FString* Id = Row.Find(TEXT("id"));
    const FString* Type = Row.Find(TEXT("phystype"));
    if (!Id || Id->IsEmpty() || !Type || Type->IsEmpty())
    {
        return false;
    }

    EMaterialType ParsedType;
    if (!ParseEnum(*Type, ParsedType))
    {
        return false;
    }

    EProcessingConstraint Constraint = EProcessingConstraint::None;
    if (const FString* Proc = Row.Find(TEXT("proc")); Proc && !Proc->IsEmpty() && !ParseEnum(*Proc, Constraint))
    {
        return false;
    }

    Asset->MaterialId = FName(**Id);
    Asset->Name = FText::FromString(Row.FindRef(TEXT("name")));
    Asset->Category = FName(*Row.FindRef(TEXT("category")));
    Asset->PhysicalType = ParsedType;
    Asset->MaterialType = ParsedType;
    Asset->Density = Number(Row, TEXT("density"));
    Asset->MeltingPoint = Number(Row, TEXT("t_melt"));
    Asset->BoilingPoint = Number(Row, TEXT("t_boil"));
    // F2a (LOG-17/D5): колонки "cp" в materials.csv НЕТ — старый код всегда падал
    // в fallback 840. Generic HeatCapacity читает specific_heat_solid (legacy cp_s —
    // fallback); 840 остаётся только когда обе колонки пусты. Фазные cp импортируются
    // отдельно ниже (Granite solid 769, csv:1052; Water liquid 4217, csv:3031).
    Asset->HeatCapacity = Number(Row, TEXT("specific_heat_solid"));
    if (Asset->HeatCapacity <= 0.f)
    {
        Asset->HeatCapacity = Number(Row, TEXT("cp_s"));
    }
    if (Asset->HeatCapacity <= 0.f)
    {
        Asset->HeatCapacity = 840.0f;
    }
    // D5/DATA-2: канонические колонки CSV; legacy-ключи cp_s/cp_l/cp_g/lf/lv — fallback.
    Asset->SpecificHeatSolid = Number(Row, TEXT("specific_heat_solid"));
    if (Asset->SpecificHeatSolid <= 0.f) { Asset->SpecificHeatSolid = Number(Row, TEXT("cp_s")); }
    Asset->SpecificHeatLiquid = Number(Row, TEXT("specific_heat_liquid"));
    if (Asset->SpecificHeatLiquid <= 0.f) { Asset->SpecificHeatLiquid = Number(Row, TEXT("cp_l")); }
    Asset->SpecificHeatGas = Number(Row, TEXT("specific_heat_gas"));
    if (Asset->SpecificHeatGas <= 0.f) { Asset->SpecificHeatGas = Number(Row, TEXT("cp_g")); }
    Asset->LatentHeatFusion = Number(Row, TEXT("latent_fusion"));
    if (Asset->LatentHeatFusion <= 0.f) { Asset->LatentHeatFusion = Number(Row, TEXT("lf")); }
    Asset->LatentHeatVaporization = Number(Row, TEXT("latent_vaporization"));
    if (Asset->LatentHeatVaporization <= 0.f) { Asset->LatentHeatVaporization = Number(Row, TEXT("lv")); }
    Asset->YoungModulus = Number(Row, TEXT("young_modulus"));
    Asset->ThermalExpansion = Number(Row, TEXT("thermal_expansion"));
    Asset->DielectricStrength = Number(Row, TEXT("dielectric_strength"));
    Asset->Emissivity = Number(Row, TEXT("emissivity"));
    Asset->Porosity = Number(Row, TEXT("porosity"));
    Asset->TensileStrength = Number(Row, TEXT("tensile_strength"));
    // F2b (LOG-17): Ea-колонка рядом с F2a specific_heat_solid/porosity/tensile.
    Asset->ActivationEnergy = Number(Row, TEXT("activation_energy"));
    // CSV strength — сжатие (D5/DATA-2 evidence: Granite 150 МПа ∈ 100–250).
    Asset->CompressiveStrength = Number(Row, TEXT("strength"));
    Asset->ThermalConductivity = Number(Row, TEXT("kth"));
    Asset->ElectricalConductivity = Number(Row, TEXT("elec"));
    Asset->LifeDrain = Number(Row, TEXT("lifedrain"));
    Asset->MemoryCapacity = Number(Row, TEXT("memory"));
    Asset->TimeResonance = Number(Row, TEXT("timeres"));
    Asset->ProcessingConstraint = Constraint;
    Asset->LoreOrigin = FText::FromString(Row.FindRef(TEXT("origin")));
    Asset->YieldPercent = Number(Row, TEXT("yield_pct"));
    Asset->Gangue = FName(*Row.FindRef(TEXT("gangue")));
    Asset->MagicalConductivity = Number(Row, TEXT("magic_cond"));
    Asset->bIsFlammable = Row.FindRef(TEXT("flammable")) == TEXT("1");

    const FString Flags = Row.FindRef(TEXT("flags"));
    Asset->bMagicallyInert = HasFlag(Flags, TEXT("inert"));
    Asset->bCorrosive = HasFlag(Flags, TEXT("corrosive"));
    Asset->bEdible = HasFlag(Flags, TEXT("edible"));
    Asset->bToxic = HasFlag(Flags, TEXT("toxic"));
    Asset->bDusty = HasFlag(Flags, TEXT("dust"));
    Asset->bParamagnetic = HasFlag(Flags, TEXT("paramagnetic"));
    Asset->bCanOxidize = HasFlag(Flags, TEXT("oxidizes"));
    Asset->bCharsWhenHeated = HasFlag(Flags, TEXT("chars"));
    Asset->bCracksWhenFrozen = HasFlag(Flags, TEXT("cracks_frozen"));
    Asset->bIsFreezable = HasFlag(Flags, TEXT("freezable"));
    Asset->bDecomposesInsteadOfMelting = HasFlag(Flags, TEXT("decomposes"));

    EBrittlenessResponse BrittlenessResponseValue = EBrittlenessResponse::Constant;
    if (const FString* Response = Row.Find(TEXT("brittle_response"));
        Response && !Response->IsEmpty() && !ParseEnum(*Response, BrittlenessResponseValue))
    {
        return false;
    }
    Asset->BrittlenessResponse = BrittlenessResponseValue;
    Asset->Affinity.Reset();

    for (int32 Slot = 1; Slot <= 2; ++Slot)
    {
        const FString SchoolKey = FString::Printf(TEXT("aff%d"), Slot);
        const FString ValueKey = FString::Printf(TEXT("aff%dv"), Slot);
        const FString School = Row.FindRef(SchoolKey);
        if (School.IsEmpty())
        {
            continue;
        }
        EElement Element;
        if (!ParseEnum(School, Element))
        {
            return false;
        }
        Asset->Affinity.Add(Element, Number(Row, *ValueKey));
    }
    return true;
}
