#pragma once

#include "CoreMinimal.h"
#include "Components/PrimitiveComponent.h"

// TERRALAB-VISUAL-2: visual-only presentation contract shared by terrain and
// TerraLab targets. Nothing in this file changes physics, collision, mass,
// transform authority or material identity.
// Unity discipline: TerraVisual prefix, no file-scope using.
namespace TerraVisual
{
    // Stencil ownership audit (2026-12-16): no production CustomDepth/Stencil
    // consumer exists in Source/Game (highlight uses DrawDebugSphere, not
    // CustomDepth). Values 200..207 are reserved for visual outline; UI/highlight
    // consumers must pick values outside this range.
    constexpr int32 StencilReservedFirst = 200;
    constexpr int32 StencilReservedLast = 207;
    constexpr int32 StencilSelectiveOutline = 200;

    // Visual-only falloff band (metres) for the terrain material zone blend.
    // Geometry, sections and collision keep the canonical GEN-2j zone rule.
    constexpr float ZoneEdgeBlendWidthM = 4.0f;

    inline bool TerraVisualIsReservedStencil(int32 Value)
    {
        return Value >= StencilReservedFirst && Value <= StencilReservedLast;
    }

    // Render-only flag toggle: does not touch collision, query or physics state.
    inline void TerraVisualApplyOutlineStencil(UPrimitiveComponent* Component, bool bEnabled)
    {
        if (Component == nullptr)
        {
            return;
        }
        Component->SetRenderCustomDepth(bEnabled);
        Component->SetCustomDepthStencilValue(bEnabled ? StencilSelectiveOutline : 0);
    }
}
