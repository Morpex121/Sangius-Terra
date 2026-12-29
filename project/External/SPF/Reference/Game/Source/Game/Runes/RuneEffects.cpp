#include "RuneEffects.h"
#include "Math/RandomStream.h"
#include "Data/RuneDataRegistry.h"

void URuneEffects::ApplyFehu(FFieldState& S, float Magnitude)
{
	S.Temperature += RuneTuning::Fehu_TemperatureDelta * Magnitude;
	S.LightFlux += RuneTuning::Fehu_LightFluxDelta * Magnitude;
}

void URuneEffects::ApplyIsa(FFieldState& S, float Magnitude)
{
	S.Temperature += RuneTuning::Isa_TemperatureDelta * Magnitude;
	S.Entropy += RuneTuning::Isa_EntropyDelta * Magnitude;
}

void URuneEffects::ApplyRaidho(FFieldState& S, float Magnitude)
{
	FVector Direction = S.Velocity.GetSafeNormal();
	if (Direction.IsZero())
	{
		Direction = FVector::ForwardVector;
	}
	S.Velocity += Direction * RuneTuning::Raidho_VelocityDelta * Magnitude;
}

void URuneEffects::ApplyUruz(FFieldState& S, float Magnitude)
{
	S.LifeForce += RuneTuning::Uruz_LifeForceDelta * Magnitude;
}

void URuneEffects::ApplyAnsuz(FFieldState& S, float Magnitude)
{
	S.Memory += RuneTuning::Ansuz_MemoryDelta * Magnitude;
}

void URuneEffects::ApplyGebo(FFieldState& S, float Magnitude)
{
	S.Gravity.Z -= RuneTuning::Gebo_GravityDelta * Magnitude;
}

void URuneEffects::ApplyWunjo(FFieldState& S, float Magnitude)
{
	S.Entropy += RuneTuning::Wunjo_EntropyDelta * Magnitude;
	S.LightFlux += RuneTuning::Wunjo_LightFluxDelta * Magnitude;
}

void URuneEffects::ApplyHagalaz(FFieldState& S, float Magnitude)
{
	S.Entropy += RuneTuning::Hagalaz_EntropyDelta * Magnitude;
	FVector Direction = S.Velocity.GetSafeNormal();
	if (Direction.IsZero())
	{
		Direction = FVector::ForwardVector;
	}
	S.Velocity += Direction * RuneTuning::Hagalaz_VelocityDelta * Magnitude;
}

void URuneEffects::ApplyNauthiz(FFieldState& S, float Magnitude)
{
	S.Resistance += RuneTuning::Nauthiz_ResistanceDelta * Magnitude;
}

namespace RuneEffectsRandom
{
#if WITH_DEV_AUTOMATION_TESTS
	// CI SEAM ONLY: when enabled, DrawPerthroRandom() returns a fixed
	// seeded sequence instead of the entropy-based stream. Compiled out
	// of gameplay builds - gameplay randomness is never seeded.
	static bool bPerthroSeedEnabled = false;
	static FRandomStream PerthroTestStream(0);
#endif

	/** Draws the Perthro multiplicative factor in [1-Shift, 1+Shift]. */
	static float DrawPerthroRandom(float Shift)
	{
		float Fraction = 0.5f;
#if WITH_DEV_AUTOMATION_TESTS
		if (bPerthroSeedEnabled)
		{
			Fraction = PerthroTestStream.FRand();
		}
		else
#endif
		{
			// Mechanic 3 (matrix.txt L270-284): absolute runtime
			// randomness - gameplay must NOT be deterministic.
			Fraction = FMath::FRand();
		}
		return 1.0f + (2.0f * Fraction - 1.0f) * Shift;
	}
}

void URuneEffects::ApplyPerthro(FFieldState& S, float Magnitude)
{
	// Mechanic 3: solo Perthro is scaled by a random multiplicative
	// factor in [1-Shift, 1+Shift] drawn PER CAST (absolute runtime
	// randomness; pair interactions stay deterministic - RuneMatrix.cpp).
	S.Memory += RuneTuning::Perthro_MemoryDelta * Magnitude * RuneEffectsRandom::DrawPerthroRandom(RuneTuning::Perthro_RandomShift);
}

#if WITH_DEV_AUTOMATION_TESTS
void URuneEffects::SetPerthroTestSeed(int32 Seed)
{
	RuneEffectsRandom::bPerthroSeedEnabled = true;
	RuneEffectsRandom::PerthroTestStream.Initialize(Seed);
}

void URuneEffects::ClearPerthroTestSeed()
{
	RuneEffectsRandom::bPerthroSeedEnabled = false;
}
#endif

void URuneEffects::ApplyJera(FFieldState& S, float Magnitude)
{
	S.TimeRate += RuneTuning::Jera_TimeRateDelta * Magnitude;
}

void URuneEffects::ApplyEihwaz(FFieldState& S, float Magnitude)
{
	S.Resistance += RuneTuning::Eihwaz_ResistanceDelta * Magnitude;
}

void URuneEffects::ApplyAlgiz(FFieldState& S, float Magnitude)
{
	S.Resistance += RuneTuning::Algiz_ResistanceDelta * Magnitude;
	S.LifeForce += RuneTuning::Algiz_LifeForceDelta * Magnitude;
}

void URuneEffects::ApplySowilo(FFieldState& S, float Magnitude)
{
	S.LightFlux += RuneTuning::Sowilo_LightFluxDelta * Magnitude;
	S.Memory += RuneTuning::Sowilo_MemoryDelta * Magnitude;
}

void URuneEffects::ApplyTiwaz(FFieldState& S, float Magnitude)
{
	S.Resistance += RuneTuning::Tiwaz_ResistanceDelta * Magnitude;
	FVector Direction = S.Velocity.GetSafeNormal();
	if (Direction.IsZero())
	{
		Direction = FVector::ForwardVector;
	}
	S.Velocity += Direction * RuneTuning::Tiwaz_VelocityDelta * Magnitude;
}

void URuneEffects::ApplyBerkana(FFieldState& S, float Magnitude)
{
	S.LifeForce += RuneTuning::Berkana_LifeForceDelta * Magnitude;
}

void URuneEffects::ApplyEhwaz(FFieldState& S, float Magnitude)
{
	S.SpaceDistortion += RuneTuning::Ehwaz_SpaceDistortionDelta * Magnitude;
}

void URuneEffects::ApplyMannaz(FFieldState& S, float Magnitude)
{
	S.Memory += RuneTuning::Mannaz_MemoryDelta * Magnitude;
}

void URuneEffects::ApplyLaguz(FFieldState& S, float Magnitude)
{
	FVector Direction = S.Velocity.GetSafeNormal();
	if (Direction.IsZero())
	{
		Direction = FVector::ForwardVector;
	}
	S.Velocity += Direction * RuneTuning::Laguz_VelocityDelta * Magnitude;
}

void URuneEffects::ApplyInguz(FFieldState& S, float Magnitude)
{
	S.LifeForce += RuneTuning::Inguz_LifeForceDelta * Magnitude;
}

void URuneEffects::ApplyDagaz(FFieldState& S, float Magnitude)
{
	S.TimeRate += RuneTuning::Dagaz_TimeRateDelta * Magnitude;
}

void URuneEffects::ApplyOthala(FFieldState& S, float Magnitude)
{
	S.Memory += RuneTuning::Othala_MemoryDelta * Magnitude;
}

void URuneEffects::ApplyWyrd(FFieldState& S, float Magnitude)
{
	S.Void += RuneTuning::Wyrd_VoidDelta * Magnitude;
}

void URuneEffects::ApplyAnaerobic(FFieldState& S, float Magnitude)
{
	S.DeathForce += RuneTuning::Anaerobic_DeathForceDelta * Magnitude;
}

void URuneEffects::ApplyChronos(FFieldState& S, float Magnitude)
{
	S.TimeRate += RuneTuning::Chronos_TimeRateDelta * Magnitude;
}

void URuneEffects::ApplyKairos(FFieldState& S, float Magnitude)
{
	S.TimeRate += RuneTuning::Kairos_TimeRateDelta * Magnitude;
}

void URuneEffects::ApplyEntropia(FFieldState& S, float Magnitude)
{
	S.Entropy += RuneTuning::Entropia_EntropyDelta * Magnitude;
}

void URuneEffects::ApplySynthesis(FFieldState& S, float Magnitude)
{
	S.Entropy += RuneTuning::Synthesis_EntropyDelta * Magnitude;
}

void URuneEffects::ApplyAether(FFieldState& S, float Magnitude)
{
	S.SpaceDistortion += RuneTuning::Aether_SpaceDistortionDelta * Magnitude;
}

void URuneEffects::ApplyAnima(FFieldState& S, float Magnitude)
{
	S.LifeForce += RuneTuning::Anima_LifeForceDelta * Magnitude;
}

void URuneEffects::ApplyPhysis(FFieldState& S, float Magnitude)
{
	S.LifeForce += RuneTuning::Physis_LifeForceDelta * Magnitude;
}

void URuneEffects::ApplyLogos(FFieldState& S, float Magnitude)
{
	S.Memory += RuneTuning::Logos_MemoryDelta * Magnitude;
}

void URuneEffects::ApplyChaos(FFieldState& S, float Magnitude)
{
	S.Entropy += RuneTuning::Chaos_EntropyDelta * Magnitude;
	S.SpaceDistortion += RuneTuning::Chaos_SpaceDistortionDelta * Magnitude;
}

void URuneEffects::ApplyCosmos(FFieldState& S, float Magnitude)
{
	S.Entropy += RuneTuning::Cosmos_EntropyDelta * Magnitude;
}

void URuneEffects::ApplyZoe(FFieldState& S, float Magnitude)
{
	S.LifeForce += RuneTuning::Zoe_LifeForceDelta * Magnitude;
}

void URuneEffects::ApplyThanatos(FFieldState& S, float Magnitude)
{
	S.DeathForce += RuneTuning::Thanatos_DeathForceDelta * Magnitude;
}

void URuneEffects::ApplyBalance(FFieldState& S, float Magnitude)
{
	S.LifeForce += (RuneTuning::Balance_NormalTarget - S.LifeForce) * RuneTuning::Balance_LifeForceDelta * Magnitude;
	S.DeathForce += (RuneTuning::Balance_NormalTarget - S.DeathForce) * RuneTuning::Balance_DeathForceDelta * Magnitude;
	S.Entropy += (RuneTuning::Balance_NormalTarget - S.Entropy) * RuneTuning::Balance_EntropyDelta * Magnitude;
}

void URuneEffects::ApplyAntagonia(FFieldState& S, float Magnitude)
{
	S.Entropy += RuneTuning::Antagonia_EntropyDelta * Magnitude;
	FVector Direction = S.Velocity.GetSafeNormal();
	if (Direction.IsZero())
	{
		Direction = FVector::ForwardVector;
	}
	S.Velocity += Direction * RuneTuning::Antagonia_VelocityDelta * Magnitude;
}

void URuneEffects::ApplyAkasha(FFieldState& S, float Magnitude)
{
	S.Memory += RuneTuning::Akasha_MemoryDelta * Magnitude;
	S.TimeRate += RuneTuning::Akasha_TimeRateDelta * Magnitude;
}

void URuneEffects::ApplyTheOne(FFieldState& S, float Magnitude)
{
	S.Temperature += RuneTuning::TheOne_TemperatureDelta * Magnitude;
	S.Charge += RuneTuning::TheOne_ChargeDelta * Magnitude;
	S.LightFlux += RuneTuning::TheOne_LightFluxDelta * Magnitude;
	S.Entropy += RuneTuning::TheOne_EntropyDelta * Magnitude;
	S.LifeForce += RuneTuning::TheOne_LifeForceDelta * Magnitude;
	S.DeathForce += RuneTuning::TheOne_DeathForceDelta * Magnitude;
	S.Void += RuneTuning::TheOne_VoidDelta * Magnitude;
	S.TimeRate += RuneTuning::TheOne_TimeRateDelta * Magnitude;
	S.Resistance += RuneTuning::TheOne_ResistanceDelta * Magnitude;
	S.Memory += RuneTuning::TheOne_MemoryDelta * Magnitude;
	S.SpaceDistortion += RuneTuning::TheOne_SpaceDistortionDelta * Magnitude;
	FVector Direction = S.Velocity.GetSafeNormal();
	if (Direction.IsZero())
	{
		Direction = FVector::ForwardVector;
	}
	S.Velocity += Direction * RuneTuning::TheOne_VelocityDelta * Magnitude;
	S.Gravity.Z -= RuneTuning::TheOne_GravityDelta * Magnitude;
}

void URuneEffects::ApplySpark(FFieldState& S, float Magnitude)
{
	S.Charge += RuneTuning::Spark_ChargeDelta * Magnitude;
}

void URuneEffects::ApplyScale(FFieldState& S, float Magnitude)
{
	S.Resistance += RuneTuning::Scale_ResistanceDelta * Magnitude;
}

void URuneEffects::ApplyClaw(FFieldState& S, float Magnitude)
{
	FVector Direction = S.Velocity.GetSafeNormal();
	if (Direction.IsZero())
	{
		Direction = FVector::ForwardVector;
	}
	S.Velocity += Direction * RuneTuning::Claw_VelocityDelta * Magnitude;
}

void URuneEffects::ApplyEye(FFieldState& S, float Magnitude)
{
	S.Memory += RuneTuning::Eye_MemoryDelta * Magnitude;
}

// B2 (SingleSource): solo-rune effect scalars are authored in docs/data/runes.csv
// and seeded into URuneData::EffectScalars (F1). ApplyRuneById reads the asset;
// the RuneTuning solo constants remain ONLY as the null-asset fallback below.
// Pairs/triples/Resonance_* stay in RuneTuning (RuneMatrix.cpp owns them).
// Unity discipline (AGENTS §3): uniquely-named namespace, no file-scope using.
namespace RuneEffectsAsset
{
	// Absent key == 0 (implicit no-delta), same contract as the F1 parity table.
	static float RuneEffectsAssetScalar(const URuneData& Data, const TCHAR* Key)
	{
		const float* Found = Data.EffectScalars.Find(FName(Key));
		return Found ? *Found : 0.0f;
	}

	// Formulas are code, coefficients are data (canon §5 / F2a): the channel
	// shape mirrors the legacy Apply* functions exactly, every number comes
	// from the asset. Balance/Perthro keep their special semantics.
	static void ApplyAssetScalars(ERuneId Id, const URuneData& Data, FFieldState& S, float Magnitude)
	{
		if (Id == ERuneId::Balance)
		{
			const float Target = RuneEffectsAssetScalar(Data, TEXT("NormalTarget"));
			S.LifeForce += (Target - S.LifeForce) * RuneEffectsAssetScalar(Data, TEXT("LifeForce")) * Magnitude;
			S.DeathForce += (Target - S.DeathForce) * RuneEffectsAssetScalar(Data, TEXT("DeathForce")) * Magnitude;
			S.Entropy += (Target - S.Entropy) * RuneEffectsAssetScalar(Data, TEXT("Entropy")) * Magnitude;
			return;
		}
		if (Id == ERuneId::Perthro)
		{
			// Mechanic 3: per-cast random factor in [1-Shift, 1+Shift]; the CI
			// seed seam is shared with the fallback path (RuneEffectsRandom).
			const float Shift = RuneEffectsAssetScalar(Data, TEXT("RandomShift"));
			S.Memory += RuneEffectsAssetScalar(Data, TEXT("Memory")) * Magnitude
				* RuneEffectsRandom::DrawPerthroRandom(Shift);
			return;
		}
		S.Temperature += RuneEffectsAssetScalar(Data, TEXT("Temperature")) * Magnitude;
		S.LightFlux += RuneEffectsAssetScalar(Data, TEXT("LightFlux")) * Magnitude;
		S.Entropy += RuneEffectsAssetScalar(Data, TEXT("Entropy")) * Magnitude;
		S.LifeForce += RuneEffectsAssetScalar(Data, TEXT("LifeForce")) * Magnitude;
		S.DeathForce += RuneEffectsAssetScalar(Data, TEXT("DeathForce")) * Magnitude;
		S.Memory += RuneEffectsAssetScalar(Data, TEXT("Memory")) * Magnitude;
		S.Resistance += RuneEffectsAssetScalar(Data, TEXT("Resistance")) * Magnitude;
		S.SpaceDistortion += RuneEffectsAssetScalar(Data, TEXT("SpaceDistortion")) * Magnitude;
		S.Void += RuneEffectsAssetScalar(Data, TEXT("Void")) * Magnitude;
		S.TimeRate += RuneEffectsAssetScalar(Data, TEXT("TimeRate")) * Magnitude;
		S.Charge += RuneEffectsAssetScalar(Data, TEXT("Charge")) * Magnitude;
		S.Gravity.Z -= RuneEffectsAssetScalar(Data, TEXT("GravityZ")) * Magnitude;
		const float VelocityDelta = RuneEffectsAssetScalar(Data, TEXT("Velocity"));
		if (VelocityDelta != 0.0f)
		{
			FVector Direction = S.Velocity.GetSafeNormal();
			if (Direction.IsZero())
			{
				Direction = FVector::ForwardVector;
			}
			S.Velocity += Direction * VelocityDelta * Magnitude;
		}
	}
}

void URuneEffects::ApplyRuneById(ERuneId Id, FFieldState& S, float Magnitude)
{
	// B2: asset-first. A null asset (registry/data unavailable) falls back to
	// the legacy RuneTuning switch; parity gates pin asset == RuneTuning.
	if (const URuneData* Data = URuneDataRegistry::GetRuneData(Id))
	{
		RuneEffectsAsset::ApplyAssetScalars(Id, *Data, S, Magnitude);
		return;
	}
	switch (Id)
	{
		case ERuneId::Fehu: ApplyFehu(S, Magnitude); break;
		case ERuneId::Isa: ApplyIsa(S, Magnitude); break;
		case ERuneId::Raidho: ApplyRaidho(S, Magnitude); break;
		case ERuneId::Uruz: ApplyUruz(S, Magnitude); break;
		case ERuneId::Ansuz: ApplyAnsuz(S, Magnitude); break;
		case ERuneId::Gebo: ApplyGebo(S, Magnitude); break;
		case ERuneId::Wunjo: ApplyWunjo(S, Magnitude); break;
		case ERuneId::Hagalaz: ApplyHagalaz(S, Magnitude); break;
		case ERuneId::Nauthiz: ApplyNauthiz(S, Magnitude); break;
		case ERuneId::Perthro: ApplyPerthro(S, Magnitude); break;
		case ERuneId::Jera: ApplyJera(S, Magnitude); break;
		case ERuneId::Eihwaz: ApplyEihwaz(S, Magnitude); break;
		case ERuneId::Algiz: ApplyAlgiz(S, Magnitude); break;
		case ERuneId::Sowilo: ApplySowilo(S, Magnitude); break;
		case ERuneId::Tiwaz: ApplyTiwaz(S, Magnitude); break;
		case ERuneId::Berkana: ApplyBerkana(S, Magnitude); break;
		case ERuneId::Ehwaz: ApplyEhwaz(S, Magnitude); break;
		case ERuneId::Mannaz: ApplyMannaz(S, Magnitude); break;
		case ERuneId::Laguz: ApplyLaguz(S, Magnitude); break;
		case ERuneId::Inguz: ApplyInguz(S, Magnitude); break;
		case ERuneId::Dagaz: ApplyDagaz(S, Magnitude); break;
		case ERuneId::Othala: ApplyOthala(S, Magnitude); break;
		case ERuneId::Wyrd: ApplyWyrd(S, Magnitude); break;
		case ERuneId::Anaerobic: ApplyAnaerobic(S, Magnitude); break;
		case ERuneId::Chronos: ApplyChronos(S, Magnitude); break;
		case ERuneId::Kairos: ApplyKairos(S, Magnitude); break;
		case ERuneId::Entropia: ApplyEntropia(S, Magnitude); break;
		case ERuneId::Synthesis: ApplySynthesis(S, Magnitude); break;
		case ERuneId::Aether: ApplyAether(S, Magnitude); break;
		case ERuneId::Anima: ApplyAnima(S, Magnitude); break;
		case ERuneId::Physis: ApplyPhysis(S, Magnitude); break;
		case ERuneId::Logos: ApplyLogos(S, Magnitude); break;
		case ERuneId::Chaos: ApplyChaos(S, Magnitude); break;
		case ERuneId::Cosmos: ApplyCosmos(S, Magnitude); break;
		case ERuneId::Zoe: ApplyZoe(S, Magnitude); break;
		case ERuneId::Thanatos: ApplyThanatos(S, Magnitude); break;
		case ERuneId::Balance: ApplyBalance(S, Magnitude); break;
		case ERuneId::Antagonia: ApplyAntagonia(S, Magnitude); break;
		case ERuneId::Akasha: ApplyAkasha(S, Magnitude); break;
		case ERuneId::TheOne: ApplyTheOne(S, Magnitude); break;
		case ERuneId::Spark: ApplySpark(S, Magnitude); break;
		case ERuneId::Scale: ApplyScale(S, Magnitude); break;
		case ERuneId::Claw: ApplyClaw(S, Magnitude); break;
		case ERuneId::Eye: ApplyEye(S, Magnitude); break;
		default: break;
	}
}




