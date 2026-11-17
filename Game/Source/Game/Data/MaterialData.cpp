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
    Profile.Density_kgm3 = Density;
    Profile.HeatCapacity_JkgK = HeatCapacity;
    Profile.MeltingPoint_K = MeltingPoint;
    Profile.BoilingPoint_K = BoilingPoint;
    Profile.ElectricalConductivity = ElectricalConductivity;
    Profile.DielectricStrength = DielectricStrength;
    Profile.YoungModulus_GPa = YoungModulus;
    Profile.Plasticity = Plasticity;
    Profile.ThermalExpansion_1perK = ThermalExpansion;
    Profile.bIsFlammable = bIsFlammable;
    Profile.bIsMagnetic = bIsMagnetic;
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
    Asset->HeatCapacity = Number(Row, TEXT("kth"));
    Asset->ElectricalConductivity = Number(Row, TEXT("elec"));
    Asset->LifeDrain = Number(Row, TEXT("lifedrain"));
    Asset->MemoryCapacity = Number(Row, TEXT("memory"));
    Asset->TimeResonance = Number(Row, TEXT("timeres"));
    Asset->ProcessingConstraint = Constraint;
    Asset->LoreOrigin = FText::FromString(Row.FindRef(TEXT("origin")));
    Asset->YieldPercent = Number(Row, TEXT("yield_pct"));
    Asset->Gangue = FName(*Row.FindRef(TEXT("gangue")));

    const FString Flags = Row.FindRef(TEXT("flags"));
    Asset->bMagicallyInert = HasFlag(Flags, TEXT("inert"));
    Asset->bCorrosive = HasFlag(Flags, TEXT("corrosive"));
    Asset->bEdible = HasFlag(Flags, TEXT("edible"));
    Asset->bToxic = HasFlag(Flags, TEXT("toxic"));
    Asset->bDusty = HasFlag(Flags, TEXT("dust"));
    Asset->bParamagnetic = HasFlag(Flags, TEXT("paramagnetic"));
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
