#pragma once

// DATA-1/F1: shared expected-scalar table for URuneData::EffectScalars parity.
// Single source for RuneParity / RuneEffectParity / ReimportNoFieldLoss so the
// three tests cannot drift apart. Values are the RuneTuning constants
// (Runes/RuneEffects.h:11-95) referenced directly, NOT a second hardcoded copy.
// Pairs/triples/Resonance_* are intentionally out of scope (RuneMatrix owns them).
//
// Unity-build discipline (AGENTS §3): everything lives in the uniquely-named
// namespace F1RuneScalarParity and is inline (header included by several .cpp
// inside one unity blob); no file-scope `using namespace`.

#include "CoreMinimal.h"
#include "Data/RuneData.h"
#include "Runes/RuneEffects.h"
#include "Runes/RuneTypes.h"

namespace F1RuneScalarParity
{
	// CSV column (docs/data/runes.csv) -> EffectScalars key. rune_id is identity,
	// not a scalar. Order is canonical for both the generator and the tests.
	struct FCsvColumn
	{
		const TCHAR* Column;
		const TCHAR* Key;
	};

	inline const FCsvColumn* CsvColumns(int32& OutCount)
	{
		static const FCsvColumn Columns[] = {
			{ TEXT("temperature"),       TEXT("Temperature") },
			{ TEXT("light_flux"),        TEXT("LightFlux") },
			{ TEXT("entropy"),           TEXT("Entropy") },
			{ TEXT("velocity"),          TEXT("Velocity") },
			{ TEXT("life_force"),        TEXT("LifeForce") },
			{ TEXT("memory"),            TEXT("Memory") },
			{ TEXT("gravity_z"),         TEXT("GravityZ") },
			{ TEXT("resistance"),        TEXT("Resistance") },
			{ TEXT("time_rate"),         TEXT("TimeRate") },
			{ TEXT("space_distortion"),  TEXT("SpaceDistortion") },
			{ TEXT("void"),              TEXT("Void") },
			{ TEXT("charge"),            TEXT("Charge") },
			{ TEXT("death_force"),       TEXT("DeathForce") },
			{ TEXT("random_shift"),      TEXT("RandomShift") },
			{ TEXT("normal_target"),     TEXT("NormalTarget") },
		};
		OutCount = UE_ARRAY_COUNT(Columns);
		return Columns;
	}

	// Canonical RuneTuning scalars for one rune. Only authored (non-implicit)
	// entries are present; a missing key means delta 0, exactly like the switch
	// in ApplyRuneById. GravityZ mirrors Gebo_GravityDelta / TheOne_GravityDelta
	// (subtracted from Gravity.Z at apply time).
	inline TMap<FName, float> ExpectedScalars(ERuneId Id)
	{
		TMap<FName, float> Out;
		auto Add = [&Out](const TCHAR* Key, float Value) { Out.Add(FName(Key), Value); };
		switch (Id)
		{
		case ERuneId::Fehu:      Add(TEXT("Temperature"), RuneTuning::Fehu_TemperatureDelta); Add(TEXT("LightFlux"), RuneTuning::Fehu_LightFluxDelta); break;
		case ERuneId::Isa:       Add(TEXT("Temperature"), RuneTuning::Isa_TemperatureDelta); Add(TEXT("Entropy"), RuneTuning::Isa_EntropyDelta); break;
		case ERuneId::Raidho:    Add(TEXT("Velocity"), RuneTuning::Raidho_VelocityDelta); break;
		case ERuneId::Uruz:      Add(TEXT("LifeForce"), RuneTuning::Uruz_LifeForceDelta); break;
		case ERuneId::Ansuz:     Add(TEXT("Memory"), RuneTuning::Ansuz_MemoryDelta); break;
		case ERuneId::Gebo:      Add(TEXT("GravityZ"), RuneTuning::Gebo_GravityDelta); break;
		case ERuneId::Wunjo:     Add(TEXT("Entropy"), RuneTuning::Wunjo_EntropyDelta); Add(TEXT("LightFlux"), RuneTuning::Wunjo_LightFluxDelta); break;
		case ERuneId::Hagalaz:   Add(TEXT("Entropy"), RuneTuning::Hagalaz_EntropyDelta); Add(TEXT("Velocity"), RuneTuning::Hagalaz_VelocityDelta); break;
		case ERuneId::Nauthiz:   Add(TEXT("Resistance"), RuneTuning::Nauthiz_ResistanceDelta); break;
		case ERuneId::Perthro:   Add(TEXT("Memory"), RuneTuning::Perthro_MemoryDelta); Add(TEXT("RandomShift"), RuneTuning::Perthro_RandomShift); break;
		case ERuneId::Jera:      Add(TEXT("TimeRate"), RuneTuning::Jera_TimeRateDelta); break;
		case ERuneId::Eihwaz:    Add(TEXT("Resistance"), RuneTuning::Eihwaz_ResistanceDelta); break;
		case ERuneId::Algiz:     Add(TEXT("Resistance"), RuneTuning::Algiz_ResistanceDelta); Add(TEXT("LifeForce"), RuneTuning::Algiz_LifeForceDelta); break;
		case ERuneId::Sowilo:    Add(TEXT("LightFlux"), RuneTuning::Sowilo_LightFluxDelta); Add(TEXT("Memory"), RuneTuning::Sowilo_MemoryDelta); break;
		case ERuneId::Tiwaz:     Add(TEXT("Resistance"), RuneTuning::Tiwaz_ResistanceDelta); Add(TEXT("Velocity"), RuneTuning::Tiwaz_VelocityDelta); break;
		case ERuneId::Berkana:   Add(TEXT("LifeForce"), RuneTuning::Berkana_LifeForceDelta); break;
		case ERuneId::Ehwaz:     Add(TEXT("SpaceDistortion"), RuneTuning::Ehwaz_SpaceDistortionDelta); break;
		case ERuneId::Mannaz:    Add(TEXT("Memory"), RuneTuning::Mannaz_MemoryDelta); break;
		case ERuneId::Laguz:     Add(TEXT("Velocity"), RuneTuning::Laguz_VelocityDelta); break;
		case ERuneId::Inguz:     Add(TEXT("LifeForce"), RuneTuning::Inguz_LifeForceDelta); break;
		case ERuneId::Dagaz:     Add(TEXT("TimeRate"), RuneTuning::Dagaz_TimeRateDelta); break;
		case ERuneId::Othala:    Add(TEXT("Memory"), RuneTuning::Othala_MemoryDelta); break;
		case ERuneId::Wyrd:      Add(TEXT("Void"), RuneTuning::Wyrd_VoidDelta); break;
		case ERuneId::Anaerobic: Add(TEXT("DeathForce"), RuneTuning::Anaerobic_DeathForceDelta); break;
		case ERuneId::Chronos:   Add(TEXT("TimeRate"), RuneTuning::Chronos_TimeRateDelta); break;
		case ERuneId::Kairos:    Add(TEXT("TimeRate"), RuneTuning::Kairos_TimeRateDelta); break;
		case ERuneId::Entropia:  Add(TEXT("Entropy"), RuneTuning::Entropia_EntropyDelta); break;
		case ERuneId::Synthesis: Add(TEXT("Entropy"), RuneTuning::Synthesis_EntropyDelta); break;
		case ERuneId::Aether:    Add(TEXT("SpaceDistortion"), RuneTuning::Aether_SpaceDistortionDelta); break;
		case ERuneId::Anima:     Add(TEXT("LifeForce"), RuneTuning::Anima_LifeForceDelta); break;
		case ERuneId::Physis:    Add(TEXT("LifeForce"), RuneTuning::Physis_LifeForceDelta); break;
		case ERuneId::Logos:     Add(TEXT("Memory"), RuneTuning::Logos_MemoryDelta); break;
		case ERuneId::Chaos:     Add(TEXT("Entropy"), RuneTuning::Chaos_EntropyDelta); Add(TEXT("SpaceDistortion"), RuneTuning::Chaos_SpaceDistortionDelta); break;
		case ERuneId::Cosmos:    Add(TEXT("Entropy"), RuneTuning::Cosmos_EntropyDelta); break;
		case ERuneId::Zoe:       Add(TEXT("LifeForce"), RuneTuning::Zoe_LifeForceDelta); break;
		case ERuneId::Thanatos:  Add(TEXT("DeathForce"), RuneTuning::Thanatos_DeathForceDelta); break;
		case ERuneId::Balance:
			Add(TEXT("LifeForce"), RuneTuning::Balance_LifeForceDelta);
			Add(TEXT("DeathForce"), RuneTuning::Balance_DeathForceDelta);
			Add(TEXT("Entropy"), RuneTuning::Balance_EntropyDelta);
			Add(TEXT("NormalTarget"), RuneTuning::Balance_NormalTarget);
			break;
		case ERuneId::Antagonia: Add(TEXT("Entropy"), RuneTuning::Antagonia_EntropyDelta); Add(TEXT("Velocity"), RuneTuning::Antagonia_VelocityDelta); break;
		case ERuneId::Akasha:    Add(TEXT("Memory"), RuneTuning::Akasha_MemoryDelta); Add(TEXT("TimeRate"), RuneTuning::Akasha_TimeRateDelta); break;
		case ERuneId::TheOne:
			Add(TEXT("Temperature"), RuneTuning::TheOne_TemperatureDelta);
			Add(TEXT("Charge"), RuneTuning::TheOne_ChargeDelta);
			Add(TEXT("Velocity"), RuneTuning::TheOne_VelocityDelta);
			Add(TEXT("GravityZ"), RuneTuning::TheOne_GravityDelta);
			Add(TEXT("LightFlux"), RuneTuning::TheOne_LightFluxDelta);
			Add(TEXT("Entropy"), RuneTuning::TheOne_EntropyDelta);
			Add(TEXT("LifeForce"), RuneTuning::TheOne_LifeForceDelta);
			Add(TEXT("DeathForce"), RuneTuning::TheOne_DeathForceDelta);
			Add(TEXT("Void"), RuneTuning::TheOne_VoidDelta);
			Add(TEXT("TimeRate"), RuneTuning::TheOne_TimeRateDelta);
			Add(TEXT("Resistance"), RuneTuning::TheOne_ResistanceDelta);
			Add(TEXT("Memory"), RuneTuning::TheOne_MemoryDelta);
			Add(TEXT("SpaceDistortion"), RuneTuning::TheOne_SpaceDistortionDelta);
			break;
		case ERuneId::Spark:     Add(TEXT("Charge"), RuneTuning::Spark_ChargeDelta); break;
		case ERuneId::Scale:     Add(TEXT("Resistance"), RuneTuning::Scale_ResistanceDelta); break;
		case ERuneId::Claw:      Add(TEXT("Velocity"), RuneTuning::Claw_VelocityDelta); break;
		case ERuneId::Eye:       Add(TEXT("Memory"), RuneTuning::Eye_MemoryDelta); break;
		default: break;
		}
		return Out;
	}

	// Asset value for a channel; absent key == 0 (implicit no-delta).
	inline float AssetScalar(const URuneData* Data, const TCHAR* Key)
	{
		if (!Data)
		{
			return 0.f;
		}
		const float* Found = Data->EffectScalars.Find(FName(Key));
		return Found ? *Found : 0.f;
	}
}