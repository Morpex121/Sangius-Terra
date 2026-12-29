// ARS-05 visual cost / art descriptor contract (DEFAULT OFF; read-only contract, no asset edits).
#pragma once

#include "CoreMinimal.h"

namespace ArsVisualCost
{
    enum class EDecision : uint8
    {
        Adopt = 0,
        Trial = 1,
        Defer = 2,
        Reject = 3,
    };

    struct FCostHints
    {
        int32 Triangles = 0;
        int32 MaterialComplexity = 1;
        int32 DrawCallsHint = 1;
    };

    struct FFallback
    {
        FString MeshPath;
        FString MaterialPath;
    };

    struct FDescriptor
    {
        FString GeometryKey;
        FVector LodBoundsCm = FVector(100.0, 100.0, 100.0);
        FString MaterialIdentity;
        TArray<FString> MaterialSlots;
        bool bInstancingEligible = false;
        bool bFoliage = false;
        bool bCastShadow = true;
        bool bVisible = true;
        FString Mobility = TEXT("Static");
        FString LodPolicy = TEXT("Auto");
        FCostHints CostHints;
        FFallback Fallback;
    };

    struct FCaps
    {
        int32 MaxMaterialSlots = 8;
        int32 MaxTriangles = 200000;
        int32 MaxMaterialComplexity = 16;
        float MaxBoundsCm = 100000.0f;
    };

    bool ValidateDescriptor(const FDescriptor& Descriptor, const FCaps& Caps, FString& OutReason);
    FString BuildCompatibilityKey(const FDescriptor& Descriptor, const FString& MaterialSlotOverrideSignature = FString());
    bool ParseDescriptorJson(const FString& Json, FDescriptor& OutDescriptor, FString& OutReason);
    EDecision ClassifyDecision(const FDescriptor& Descriptor, const FCaps& Caps,
                               bool bMeasuredEvidenceAvailable, bool bMeetsMeasuredBudget,
                               bool bMutableCompatible, FString& OutReason);
    inline bool IsDefaultActivationEnabled() { return false; }
}
