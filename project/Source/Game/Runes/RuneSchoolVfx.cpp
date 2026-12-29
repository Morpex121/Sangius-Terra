#include "RuneSchoolVfx.h"

#include "Runes/RunePhysicsTypes.h"
#include "NiagaraSystem.h"
#include "Misc/PackageName.h"

namespace
{
    // Unity-blob unique prefix. Load a Niagara system by object path (nullptr if absent).
    UNiagaraSystem* RuneSchoolVfxLoadPath(const TCHAR* Path)
    {
        return FPackageName::DoesPackageExist(FSoftObjectPath(Path).GetLongPackageName()) ? LoadObject<UNiagaraSystem>(nullptr, Path) : nullptr;
    }
}

UNiagaraSystem* RuneSchoolVfx::LoadSchoolSystem(EElement School)
{
    switch (School)
    {
    case EElement::Fire:      return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Fire.NS_Free_Spells_Aura_Fire"));
    case EElement::Ice:       return RuneSchoolVfxLoadPath(TEXT("/Game/ArrowTrail/FX/NS_ArrowTrail_Ice.NS_ArrowTrail_Ice"));
    case EElement::Motion:    return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Air.NS_Free_Spells_Aura_Air"));
    case EElement::Wind:      return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Air.NS_Free_Spells_Aura_Air"));
    case EElement::Life:      return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Healing.NS_Free_Spells_Aura_Healing"));
    case EElement::Nature:    return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Healing.NS_Free_Spells_Aura_Healing"));
    case EElement::Death:     return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Soul.NS_Free_Spells_Aura_Soul"));
    case EElement::Blood:     return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Soul.NS_Free_Spells_Aura_Soul"));
    case EElement::Gravity:   return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Circle.NS_Free_Spells_Circle"));
    case EElement::Knowledge: return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Mana.NS_Free_Spells_Aura_Mana"));
    case EElement::Order:     return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Mana.NS_Free_Spells_Aura_Mana"));
    case EElement::Illusion:  return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Mana.NS_Free_Spells_Aura_Mana"));
    case EElement::Space:     return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Shockwave.NS_Free_Spells_Shockwave"));
    case EElement::Chaos:     return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Explosion.NS_Free_Spells_Explosion"));
    case EElement::Time:      return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Notes.NS_Free_Spells_Aura_Notes"));
    case EElement::Memory:    return RuneSchoolVfxLoadPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Notes.NS_Free_Spells_Aura_Notes"));
    default:                  return nullptr; // None: no semantic burst
    }
}

float RuneSchoolVfx::ResonanceScale(float Resonance)
{
    const float Baseline = RunePhysicsTuning::CosmicRadiusUU(10.f);
    return RunePhysicsTuning::CosmicRadiusUU(Resonance) / Baseline;
}
