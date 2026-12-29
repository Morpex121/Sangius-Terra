#pragma once

#include "CoreMinimal.h"

// TERRALAB-PLAYABLE-EXPERIENCE-3: strict activation seam for the Playable
// layer. Only the authored L_TerraLab map (optionally with a UE PIE package
// prefix UEDPIE_<number>_) activates the director. Similar names such as
// L_TerraLab2, MyL_TerraLab, L_TerraLab_Test or X_L_TerraLab are rejected so a
// test world or another map cannot get Playable actors/station content.
namespace PlayableLabMapGate
{
    inline FString StripPiePrefix(const FString& MapName)
    {
        static const FString PiePrefix(TEXT("UEDPIE_"));
        if (!MapName.StartsWith(PiePrefix, ESearchCase::IgnoreCase))
        {
            return MapName;
        }
        const int32 AfterPrefix = PiePrefix.Len();
        int32 Underscore = INDEX_NONE;
        for (int32 Index = AfterPrefix; Index < MapName.Len(); ++Index)
        {
            if (MapName[Index] == TEXT('_'))
            {
                Underscore = Index;
                break;
            }
            if (!FChar::IsDigit(MapName[Index]))
            {
                return MapName;
            }
        }
        if (Underscore == INDEX_NONE || Underscore == AfterPrefix)
        {
            return MapName;
        }
        return MapName.Mid(Underscore + 1);
    }

    inline bool IsTerraLabMap(const FString& MapName)
    {
        return StripPiePrefix(MapName).Equals(TEXT("L_TerraLab"), ESearchCase::CaseSensitive);
    }
}
