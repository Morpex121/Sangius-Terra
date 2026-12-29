// ARS-05 descriptor validation / compatibility / parsing implementation.
#include "ARS/ArsVisualCostContract.h"
#include "Dom/JsonObject.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace ArsVisualCost
{
    static bool IsAllowedDescriptorField(const FString& Key)
    {
        static const TSet<FString> Allowed = {
            TEXT("geometry_key"), TEXT("lod_bounds_cm"), TEXT("material_identity"), TEXT("material_slots"),
            TEXT("instancing_eligible"), TEXT("foliage"), TEXT("cast_shadow"), TEXT("visible"),
            TEXT("mobility"), TEXT("lod_policy"), TEXT("cost_hints"), TEXT("fallback")
        };
        return Allowed.Contains(Key);
    }

    bool ValidateDescriptor(const FDescriptor& Descriptor, const FCaps& Caps, FString& OutReason)
    {
        OutReason.Reset();
        if (Descriptor.GeometryKey.IsEmpty())
        {
            OutReason = TEXT("MISSING_GEOMETRY_KEY");
            return false;
        }
        if (Descriptor.MaterialIdentity.IsEmpty())
        {
            OutReason = TEXT("MISSING_MATERIAL_IDENTITY");
            return false;
        }
        if (Descriptor.MaterialSlots.Num() > Caps.MaxMaterialSlots)
        {
            OutReason = TEXT("MATERIAL_SLOT_CAP_EXCEEDED");
            return false;
        }
        for (const FString& Slot : Descriptor.MaterialSlots)
        {
            if (Slot.IsEmpty())
            {
                OutReason = TEXT("EMPTY_MATERIAL_SLOT");
                return false;
            }
        }
        const FVector B = Descriptor.LodBoundsCm;
        if (!FMath::IsFinite(B.X) || !FMath::IsFinite(B.Y) || !FMath::IsFinite(B.Z)
            || B.X <= 0.0f || B.Y <= 0.0f || B.Z <= 0.0f
            || B.X > Caps.MaxBoundsCm || B.Y > Caps.MaxBoundsCm || B.Z > Caps.MaxBoundsCm)
        {
            OutReason = TEXT("INVALID_LOD_BOUNDS");
            return false;
        }
        if (Descriptor.CostHints.Triangles < 0 || Descriptor.CostHints.Triangles > Caps.MaxTriangles)
        {
            OutReason = TEXT("TRIANGLE_CAP_EXCEEDED");
            return false;
        }
        if (Descriptor.CostHints.MaterialComplexity < 0 || Descriptor.CostHints.MaterialComplexity > Caps.MaxMaterialComplexity)
        {
            OutReason = TEXT("MATERIAL_COMPLEXITY_CAP_EXCEEDED");
            return false;
        }
        if (Descriptor.CostHints.DrawCallsHint < 0)
        {
            OutReason = TEXT("INVALID_DRAWCALL_HINT");
            return false;
        }
        if (Descriptor.Mobility != TEXT("Static") && Descriptor.Mobility != TEXT("Stationary") && Descriptor.Mobility != TEXT("Movable"))
        {
            OutReason = TEXT("INVALID_MOBILITY");
            return false;
        }
        if (Descriptor.LodPolicy != TEXT("Auto") && Descriptor.LodPolicy != TEXT("ForcedManual") && Descriptor.LodPolicy != TEXT("None"))
        {
            OutReason = TEXT("INVALID_LOD_POLICY");
            return false;
        }
        if (Descriptor.Fallback.MeshPath.IsEmpty() || Descriptor.Fallback.MaterialPath.IsEmpty())
        {
            OutReason = TEXT("MISSING_FALLBACK");
            return false;
        }
        return true;
    }

    FString BuildCompatibilityKey(const FDescriptor& Descriptor, const FString& MaterialSlotOverrideSignature)
    {
        FString Key = FString::Printf(TEXT("mesh=%s|mat=%s|matslots="), *Descriptor.GeometryKey, *Descriptor.MaterialIdentity);
        for (const FString& Slot : Descriptor.MaterialSlots)
        {
            Key += Slot;
            Key += TEXT(",");
        }
        Key += FString::Printf(TEXT("|overrides=%s|shadow=%d|vis=%d|mobility=%s|lod=%s|inst=%d|foliage=%d|lit=%d"),
            *MaterialSlotOverrideSignature, Descriptor.bCastShadow ? 1 : 0, Descriptor.bVisible ? 1 : 0,
            *Descriptor.Mobility, *Descriptor.LodPolicy, Descriptor.bInstancingEligible ? 1 : 0,
            Descriptor.bFoliage ? 1 : 0, 1);
        return Key;
    }

    bool ParseDescriptorJson(const FString& Json, FDescriptor& OutDescriptor, FString& OutReason)
    {
        OutReason.Reset();
        OutDescriptor = FDescriptor();
        TSharedPtr<FJsonObject> Obj;
        if (!FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Obj) || !Obj.IsValid())
        {
            OutReason = TEXT("INVALID_JSON");
            return false;
        }
        for (const auto& Pair : Obj->Values)
        {
            const FString Key(*Pair.Key);
            if (!IsAllowedDescriptorField(Key))
            {
                OutReason = FString::Printf(TEXT("UNKNOWN_FIELD:%s"), *Key);
                return false;
            }
        }
        auto ReadStringField = [&Obj, &OutReason](const TCHAR* Name, FString& Out) -> bool
        {
            const TSharedPtr<FJsonValue> Field = Obj->TryGetField(Name);
            if (!Field.IsValid()) { return true; }
            if (Field->Type != EJson::String || !Field->TryGetString(Out))
            {
                OutReason = FString::Printf(TEXT("INVALID_FIELD_TYPE:%s"), Name);
                return false;
            }
            return true;
        };
        auto ReadBoolField = [&Obj, &OutReason](const TCHAR* Name, bool& Out) -> bool
        {
            const TSharedPtr<FJsonValue> Field = Obj->TryGetField(Name);
            if (!Field.IsValid()) { return true; }
            if (Field->Type != EJson::Boolean || !Field->TryGetBool(Out))
            {
                OutReason = FString::Printf(TEXT("INVALID_FIELD_TYPE:%s"), Name);
                return false;
            }
            return true;
        };
        const TSharedPtr<FJsonValue> GeoField = Obj->TryGetField(TEXT("geometry_key"));
        FString GeoKey;
        if (!GeoField.IsValid() || GeoField->Type != EJson::String || !GeoField->TryGetString(GeoKey) || GeoKey.IsEmpty())
        {
            OutReason = TEXT("MISSING_GEOMETRY_KEY");
            return false;
        }
        OutDescriptor.GeometryKey = GeoKey;
        const TSharedPtr<FJsonValue> MatField = Obj->TryGetField(TEXT("material_identity"));
        FString MatId;
        if (!MatField.IsValid() || MatField->Type != EJson::String || !MatField->TryGetString(MatId) || MatId.IsEmpty())
        {
            OutReason = TEXT("MISSING_MATERIAL_IDENTITY");
            return false;
        }
        OutDescriptor.MaterialIdentity = MatId;
        const TArray<TSharedPtr<FJsonValue>>* BoundsArray = nullptr;
        if (!Obj->TryGetArrayField(TEXT("lod_bounds_cm"), BoundsArray) || !BoundsArray || BoundsArray->Num() != 3)
        {
            OutReason = TEXT("INVALID_LOD_BOUNDS");
            return false;
        }
        double Bx = 0.0, By = 0.0, Bz = 0.0;
        if ((*BoundsArray)[0]->Type != EJson::Number || (*BoundsArray)[1]->Type != EJson::Number || (*BoundsArray)[2]->Type != EJson::Number
            || !(*BoundsArray)[0]->TryGetNumber(Bx) || !(*BoundsArray)[1]->TryGetNumber(By) || !(*BoundsArray)[2]->TryGetNumber(Bz))
        {
            OutReason = TEXT("INVALID_LOD_BOUNDS");
            return false;
        }
        OutDescriptor.LodBoundsCm = FVector(Bx, By, Bz);
        if (Obj->HasField(TEXT("material_slots")))
        {
            const TArray<TSharedPtr<FJsonValue>>* SlotsArray = nullptr;
            if (!Obj->TryGetArrayField(TEXT("material_slots"), SlotsArray) || !SlotsArray)
            {
                OutReason = TEXT("INVALID_FIELD_TYPE:material_slots");
                return false;
            }
            for (const TSharedPtr<FJsonValue>& Value : *SlotsArray)
            {
                FString Slot;
                if (!Value.IsValid() || Value->Type != EJson::String || !Value->TryGetString(Slot))
                {
                    OutReason = TEXT("INVALID_MATERIAL_SLOTS");
                    return false;
                }
                OutDescriptor.MaterialSlots.Add(Slot);
            }
        }
        if (!ReadBoolField(TEXT("instancing_eligible"), OutDescriptor.bInstancingEligible)
            || !ReadBoolField(TEXT("foliage"), OutDescriptor.bFoliage)
            || !ReadBoolField(TEXT("cast_shadow"), OutDescriptor.bCastShadow)
            || !ReadBoolField(TEXT("visible"), OutDescriptor.bVisible)
            || !ReadStringField(TEXT("mobility"), OutDescriptor.Mobility)
            || !ReadStringField(TEXT("lod_policy"), OutDescriptor.LodPolicy))
        {
            return false;
        }
        const TSet<FString> HintsAllowed = { TEXT("triangles"), TEXT("material_complexity"), TEXT("draw_calls_hint") };
        if (Obj->HasField(TEXT("cost_hints")))
        {
            const TSharedPtr<FJsonObject>* HintsObj = nullptr;
            if (!Obj->TryGetObjectField(TEXT("cost_hints"), HintsObj) || !HintsObj || !HintsObj->IsValid())
            {
                OutReason = TEXT("INVALID_FIELD_TYPE:cost_hints");
                return false;
            }
            for (const auto& Pair : (*HintsObj)->Values)
            {
                const FString Key(*Pair.Key);
                if (!HintsAllowed.Contains(Key))
                {
                    OutReason = FString::Printf(TEXT("UNKNOWN_NESTED_FIELD:cost_hints.%s"), *Key);
                    return false;
                }
            }
            const TSharedPtr<FJsonObject> Hints = *HintsObj;
            int32* Targets[3] = { &OutDescriptor.CostHints.Triangles, &OutDescriptor.CostHints.MaterialComplexity, &OutDescriptor.CostHints.DrawCallsHint };
            const TCHAR* Names[3] = { TEXT("triangles"), TEXT("material_complexity"), TEXT("draw_calls_hint") };
            for (int32 i = 0; i < 3; ++i)
            {
                const TSharedPtr<FJsonValue> Field = Hints->TryGetField(Names[i]);
                if (Field.IsValid() && (Field->Type != EJson::Number || !Hints->TryGetNumberField(Names[i], *Targets[i])))
                {
                    OutReason = FString::Printf(TEXT("INVALID_FIELD_TYPE:cost_hints.%s"), Names[i]);
                    return false;
                }
            }
        }
        const TSet<FString> FallbackAllowed = { TEXT("mesh_path"), TEXT("material_path") };
        if (Obj->HasField(TEXT("fallback")))
        {
            const TSharedPtr<FJsonObject>* FallbackObj = nullptr;
            if (!Obj->TryGetObjectField(TEXT("fallback"), FallbackObj) || !FallbackObj || !FallbackObj->IsValid())
            {
                OutReason = TEXT("INVALID_FIELD_TYPE:fallback");
                return false;
            }
            for (const auto& Pair : (*FallbackObj)->Values)
            {
                const FString Key(*Pair.Key);
                if (!FallbackAllowed.Contains(Key))
                {
                    OutReason = FString::Printf(TEXT("UNKNOWN_NESTED_FIELD:fallback.%s"), *Key);
                    return false;
                }
            }
            const TSharedPtr<FJsonObject> Fallback = *FallbackObj;
            const TSharedPtr<FJsonValue> MeshField = Fallback->TryGetField(TEXT("mesh_path"));
            if (MeshField.IsValid() && (MeshField->Type != EJson::String || !Fallback->TryGetStringField(TEXT("mesh_path"), OutDescriptor.Fallback.MeshPath)))
            {
                OutReason = TEXT("INVALID_FIELD_TYPE:fallback.mesh_path");
                return false;
            }
            const TSharedPtr<FJsonValue> MaterialField = Fallback->TryGetField(TEXT("material_path"));
            if (MaterialField.IsValid() && (MaterialField->Type != EJson::String || !Fallback->TryGetStringField(TEXT("material_path"), OutDescriptor.Fallback.MaterialPath)))
            {
                OutReason = TEXT("INVALID_FIELD_TYPE:fallback.material_path");
                return false;
            }
        }
        FCaps Caps;
        if (!ValidateDescriptor(OutDescriptor, Caps, OutReason))
        {
            return false;
        }
        return true;
    }

    EDecision ClassifyDecision(const FDescriptor& Descriptor, const FCaps& Caps,
                               bool bMeasuredEvidenceAvailable, bool bMeetsMeasuredBudget,
                               bool bMutableCompatible, FString& OutReason)
    {
        OutReason.Reset();
        if (!ValidateDescriptor(Descriptor, Caps, OutReason))
        {
            OutReason = TEXT("REJECT_INVALID:") + OutReason;
            return EDecision::Reject;
        }
        if (!bMutableCompatible)
        {
            OutReason = TEXT("REJECT_INCOMPATIBLE_OWNERSHIP");
            return EDecision::Reject;
        }
        if (!bMeasuredEvidenceAvailable)
        {
            OutReason = TEXT("TRIAL_MEASUREMENT_PENDING");
            return EDecision::Trial;
        }
        if (!bMeetsMeasuredBudget)
        {
            OutReason = TEXT("DEFER_BUDGET_EXCEEDED");
            return EDecision::Defer;
        }
        OutReason = TEXT("ADOPT_MEASURED_SCOPED");
        return EDecision::Adopt;
    }
}
