#pragma once

#include "CoreMinimal.h"
#include "Data/RuneData.h"

class UNiagaraSystem;

// LOG-44 addendum (owner VFX direction): every school reads as its meaning. When a
// rune has no authored per-rune impact VFX (or the config import fails), the cast
// falls back to the school's semantic Free_Spells Niagara instead of a generic blob.
namespace RuneSchoolVfx
{
    // Semantic school -> Niagara system (nullptr for None / unmapped). Free/owned only.
    UNiagaraSystem* LoadSchoolSystem(EElement School);

    // Resonance-scaled VFX size factor: same sqrt curve as the cosmic sphere,
    // normalised so R10 = 1.0 (baseline), R100 ~1.84, R400 ~3.06. Progression is
    // visible in the effect size, not just the sphere.
    float ResonanceScale(float Resonance);
}
