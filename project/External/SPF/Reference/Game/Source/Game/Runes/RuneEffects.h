#pragma once

#include "CoreMinimal.h"
#include "FieldState.h"
#include "RuneTypes.h"
#include "RuneEffects.generated.h"

namespace RuneTuning
{
	// B2 (SingleSource): the solo-rune scalars below (Level 1 .. Dragon Blood)
	// are now the NULL-ASSET FALLBACK of URuneEffects::ApplyRuneById. The
	// authored source is docs/data/runes.csv -> URuneData::EffectScalars (F1);
	// parity gates pin asset == these constants. Pairs/triples/Resonance_*
	// remain canonical here (RuneMatrix.cpp owns them).
	// Level 1
	constexpr float Fehu_TemperatureDelta = 100.f;
	constexpr float Fehu_LightFluxDelta = 50.f;
	constexpr float Isa_TemperatureDelta = -100.f;
	constexpr float Isa_EntropyDelta = 0.02f;
	constexpr float Raidho_VelocityDelta = 10.f;

	// Level 2
	constexpr float Uruz_LifeForceDelta = 0.1f;
	constexpr float Ansuz_MemoryDelta = 0.1f;
	constexpr float Gebo_GravityDelta = 5.f;
	constexpr float Wunjo_EntropyDelta = -0.02f;
	constexpr float Wunjo_LightFluxDelta = 30.f;
	constexpr float Hagalaz_EntropyDelta = 0.05f;
	constexpr float Hagalaz_VelocityDelta = 20.f;
	constexpr float Nauthiz_ResistanceDelta = 0.1f;

	// Level 3
	constexpr float Perthro_MemoryDelta = 0.08f;
	// Mechanic 3: the nominal Memory delta above is scaled by a random
	// multiplicative factor in [1-Shift, 1+Shift] per cast - absolute
	// runtime randomness (never seeded in gameplay). BALANCE.
	constexpr float Perthro_RandomShift = 0.25f;
	constexpr float Jera_TimeRateDelta = 0.25f;
	constexpr float Eihwaz_ResistanceDelta = 0.15f;
	constexpr float Algiz_ResistanceDelta = 0.12f;
	constexpr float Algiz_LifeForceDelta = 0.08f;
	constexpr float Sowilo_LightFluxDelta = 40.f;
	constexpr float Sowilo_MemoryDelta = 0.06f;
	constexpr float Tiwaz_ResistanceDelta = 0.1f;
	constexpr float Tiwaz_VelocityDelta = 15.f;
	constexpr float Berkana_LifeForceDelta = 0.15f;
	constexpr float Ehwaz_SpaceDistortionDelta = 0.08f;
	constexpr float Mannaz_MemoryDelta = 0.15f;
	constexpr float Laguz_VelocityDelta = 12.f;
	constexpr float Inguz_LifeForceDelta = 0.12f;

	// Level 4
	constexpr float Dagaz_TimeRateDelta = 0.2f;
	constexpr float Othala_MemoryDelta = 0.2f;
	constexpr float Wyrd_VoidDelta = 0.3f;
	constexpr float Anaerobic_DeathForceDelta = 0.15f;
	constexpr float Chronos_TimeRateDelta = 0.5f;
	constexpr float Kairos_TimeRateDelta = -0.25f;
	constexpr float Entropia_EntropyDelta = 0.1f;
	constexpr float Synthesis_EntropyDelta = -0.1f;
	constexpr float Aether_SpaceDistortionDelta = 0.15f;
	constexpr float Anima_LifeForceDelta = 0.2f;

	// Level 5
	constexpr float Physis_LifeForceDelta = 0.25f;
	constexpr float Logos_MemoryDelta = 0.3f;
	constexpr float Chaos_EntropyDelta = 0.15f;
	constexpr float Chaos_SpaceDistortionDelta = 0.15f;
	constexpr float Cosmos_EntropyDelta = -0.15f;
	constexpr float Zoe_LifeForceDelta = 0.35f;
	constexpr float Thanatos_DeathForceDelta = 0.3f;
	constexpr float Balance_LifeForceDelta = 0.5f;
	constexpr float Balance_DeathForceDelta = 0.5f;
	constexpr float Balance_EntropyDelta = 0.5f;
	constexpr float Balance_NormalTarget = 0.5f;
	constexpr float Antagonia_EntropyDelta = 0.12f;
	constexpr float Antagonia_VelocityDelta = 25.f;

	// Level 6
	constexpr float Akasha_MemoryDelta = 0.4f;
	constexpr float Akasha_TimeRateDelta = 0.3f;
	constexpr float TheOne_TemperatureDelta = 10.f;
	constexpr float TheOne_ChargeDelta = 5.f;
	constexpr float TheOne_VelocityDelta = 5.f;
	constexpr float TheOne_GravityDelta = 1.f;
	constexpr float TheOne_LightFluxDelta = 10.f;
	constexpr float TheOne_EntropyDelta = 0.02f;
	constexpr float TheOne_LifeForceDelta = 0.05f;
	constexpr float TheOne_DeathForceDelta = 0.05f;
	constexpr float TheOne_VoidDelta = 0.05f;
	constexpr float TheOne_TimeRateDelta = 0.05f;
	constexpr float TheOne_ResistanceDelta = 0.05f;
	constexpr float TheOne_MemoryDelta = 0.05f;
	constexpr float TheOne_SpaceDistortionDelta = 0.05f;

	// Dragon Blood
	constexpr float Spark_ChargeDelta = 25.f;
	constexpr float Scale_ResistanceDelta = 0.25f;
	constexpr float Claw_VelocityDelta = 30.f;
	constexpr float Eye_MemoryDelta = 0.3f;

	// Pair interactions
	constexpr float FehuRaidho_TempDelta = 50.f;
	constexpr float FehuRaidho_VelDelta  = 50.f;
	constexpr float RaidhoFehu_TempDelta = 30.f;
	constexpr float RaidhoFehu_VelDelta  = 30.f;
	constexpr float IsaRaidho_TempDelta  = -30.f;
	constexpr float IsaRaidho_VelDelta   = 30.f;
	constexpr float RaidhoIsa_TempDelta  = -20.f;
	constexpr float RaidhoIsa_VelDelta   = 20.f;
	constexpr float RaidhoRaidho_VelDelta = 20.f;

	constexpr float PairFehuUruz_Temperature = 40.f;
	constexpr float PairFehuUruz_LifeForce = 0.24f;

	constexpr float PairFehuAnsuz_Temperature = 20.f;
	constexpr float PairFehuAnsuz_Memory = 0.24f;

	constexpr float PairFehuGebo_Temperature = 15.f;
	constexpr float PairFehuGebo_LifeForce = 0.16f;
	constexpr float PairFehuGebo_Entropy = -0.08f;

	constexpr float PairFehuWunjo_Temperature = 25.f;
	constexpr float PairFehuWunjo_LifeForce = 0.20f;
	constexpr float PairFehuWunjo_Entropy = -0.12f;

	constexpr float PairFehuHagalaz_Temperature = 50.f;
	constexpr float PairFehuHagalaz_Entropy = 0.28f;
	constexpr float PairFehuHagalaz_Memory = -0.08f;

	constexpr float PairFehuNauthiz_Temperature = 30.f;
	constexpr float PairFehuNauthiz_LifeForce = -0.08f;
	constexpr float PairFehuNauthiz_Entropy = -0.16f;

	constexpr float PairFehuPerthro_Temperature = 20.f;
	constexpr float PairFehuPerthro_Entropy = 0.12f;
	constexpr float PairFehuPerthro_Memory = 0.20f;

	constexpr float PairIsaUruz_Temperature = -30.f;
	constexpr float PairIsaUruz_LifeForce = 0.16f;
	constexpr float PairIsaUruz_Entropy = -0.08f;

	constexpr float PairIsaAnsuz_Temperature = -20.f;
	constexpr float PairIsaAnsuz_Entropy = -0.08f;
	constexpr float PairIsaAnsuz_Memory = 0.32f;

	constexpr float PairIsaGebo_Temperature = -15.f;
	constexpr float PairIsaGebo_LifeForce = 0.12f;
	constexpr float PairIsaGebo_Entropy = -0.16f;

	constexpr float PairIsaWunjo_Temperature = -20.f;
	constexpr float PairIsaWunjo_LifeForce = 0.16f;
	constexpr float PairIsaWunjo_Entropy = -0.20f;

	constexpr float PairIsaHagalaz_Temperature = -50.f;
	constexpr float PairIsaHagalaz_LifeForce = -0.12f;
	constexpr float PairIsaHagalaz_Entropy = 0.24f;

	constexpr float PairIsaNauthiz_Temperature = -35.f;
	constexpr float PairIsaNauthiz_LifeForce = -0.08f;
	constexpr float PairIsaNauthiz_Entropy = -0.24f;
	constexpr float PairIsaNauthiz_Memory = 0.08f;

	constexpr float PairIsaPerthro_Temperature = -25.f;
	constexpr float PairIsaPerthro_Entropy = 0.08f;
	constexpr float PairIsaPerthro_Memory = 0.28f;

	constexpr float PairRaidhoUruz_Temperature = 10.f;
	constexpr float PairRaidhoUruz_LifeForce = 0.28f;
	constexpr float PairRaidhoUruz_Entropy = -0.08f;

	constexpr float PairRaidhoAnsuz_Entropy = -0.08f;
	constexpr float PairRaidhoAnsuz_Memory = 0.28f;

	constexpr float PairRaidhoGebo_LifeForce = 0.20f;
	constexpr float PairRaidhoGebo_Entropy = -0.12f;
	constexpr float PairRaidhoGebo_Memory = 0.12f;

	constexpr float PairRaidhoWunjo_LifeForce = 0.24f;
	constexpr float PairRaidhoWunjo_Entropy = -0.20f;
	constexpr float PairRaidhoWunjo_Memory = 0.08f;

	constexpr float PairRaidhoHagalaz_Temperature = 15.f;
	constexpr float PairRaidhoHagalaz_LifeForce = -0.08f;
	constexpr float PairRaidhoHagalaz_Entropy = 0.32f;
	constexpr float PairRaidhoHagalaz_Memory = -0.12f;

	constexpr float PairRaidhoNauthiz_LifeForce = -0.08f;
	constexpr float PairRaidhoNauthiz_Entropy = -0.20f;
	constexpr float PairRaidhoNauthiz_Memory = 0.16f;

	constexpr float PairRaidhoPerthro_LifeForce = 0.08f;
	constexpr float PairRaidhoPerthro_Entropy = 0.16f;
	constexpr float PairRaidhoPerthro_Memory = 0.24f;

	// Pair matrix 2B: remaining 30 unordered pairs of the Fehu..Perthro set
	// (MVP balance values, symmetric interactions). Perthro pairs are
	// deterministic temporary approximations, not random magic.
	constexpr float PairFehuFehu_Temperature = 50.f;
	constexpr float PairFehuFehu_LightFlux = 25.f;

	constexpr float PairIsaIsa_Temperature = -50.f;
	constexpr float PairIsaIsa_Entropy = 0.02f;

	constexpr float PairUruzUruz_LifeForce = 0.15f;

	constexpr float PairUruzAnsuz_LifeForce = 0.05f;
	constexpr float PairUruzAnsuz_Memory = 0.15f;

	constexpr float PairUruzGebo_LifeForce = 0.05f;
	constexpr float PairUruzGebo_Resistance = 0.10f;
	constexpr float PairUruzGebo_GravityZ = -2.f;

	constexpr float PairUruzWunjo_LifeForce = 0.10f;
	constexpr float PairUruzWunjo_Entropy = -0.05f;

	constexpr float PairUruzHagalaz_LifeForce = -0.15f;
	constexpr float PairUruzHagalaz_Entropy = 0.15f;

	constexpr float PairUruzNauthiz_Resistance = 0.15f;
	constexpr float PairUruzNauthiz_LifeForce = 0.05f;

	constexpr float PairUruzPerthro_LifeForce = 0.05f;
	constexpr float PairUruzPerthro_Entropy = 0.08f;
	constexpr float PairUruzPerthro_Memory = 0.08f;

	constexpr float PairAnsuzAnsuz_Memory = 0.20f;

	constexpr float PairAnsuzGebo_Memory = 0.15f;
	constexpr float PairAnsuzGebo_GravityZ = -2.f;

	constexpr float PairAnsuzWunjo_Memory = 0.15f;
	constexpr float PairAnsuzWunjo_Entropy = -0.05f;

	constexpr float PairAnsuzHagalaz_Memory = 0.10f;
	constexpr float PairAnsuzHagalaz_Entropy = 0.05f;

	constexpr float PairAnsuzNauthiz_Memory = 0.15f;
	constexpr float PairAnsuzNauthiz_Resistance = 0.05f;

	constexpr float PairAnsuzPerthro_Memory = 0.20f;
	constexpr float PairAnsuzPerthro_Entropy = 0.05f;

	constexpr float PairGeboGebo_GravityZ = -10.f;

	constexpr float PairGeboWunjo_GravityZ = -2.f;
	constexpr float PairGeboWunjo_Entropy = -0.05f;

	constexpr float PairGeboHagalaz_GravityZ = -5.f;
	constexpr float PairGeboHagalaz_VelocityX = 10.f;
	constexpr float PairGeboHagalaz_Entropy = 0.10f;

	constexpr float PairGeboNauthiz_GravityZ = -3.f;
	constexpr float PairGeboNauthiz_Resistance = 0.15f;

	constexpr float PairGeboPerthro_GravityZ = -3.f;
	constexpr float PairGeboPerthro_Entropy = 0.08f;
	constexpr float PairGeboPerthro_Memory = 0.05f;

	constexpr float PairWunjoWunjo_Entropy = -0.10f;
	constexpr float PairWunjoWunjo_LightFlux = 30.f;

	constexpr float PairWunjoHagalaz_Entropy = -0.05f;
	constexpr float PairWunjoHagalaz_LightFlux = 15.f;

	constexpr float PairWunjoNauthiz_Entropy = -0.05f;
	constexpr float PairWunjoNauthiz_Resistance = 0.10f;

	constexpr float PairWunjoPerthro_Entropy = -0.03f;
	constexpr float PairWunjoPerthro_Memory = 0.10f;

	constexpr float PairHagalazHagalaz_Entropy = 0.15f;
	constexpr float PairHagalazHagalaz_VelocityX = 20.f;

	constexpr float PairHagalazNauthiz_Entropy = -0.05f;
	constexpr float PairHagalazNauthiz_Resistance = 0.10f;

	constexpr float PairHagalazPerthro_Entropy = 0.15f;
	constexpr float PairHagalazPerthro_VelocityX = 10.f;
	constexpr float PairHagalazPerthro_Memory = 0.05f;

	constexpr float PairNauthizNauthiz_Resistance = 0.20f;

	constexpr float PairNauthizPerthro_Resistance = 0.10f;
	constexpr float PairNauthizPerthro_Entropy = 0.05f;
	constexpr float PairNauthizPerthro_Memory = 0.05f;

	constexpr float PairPerthroPerthro_Memory = 0.15f;
	constexpr float PairPerthroPerthro_Entropy = 0.10f;

	// Triple interactions
	constexpr float FehuIsaFehu_TempDelta = 150.f;
	constexpr float FehuIsaFehu_ShockMult = 1.5f;
	constexpr float IsaFehuIsa_TempDelta  = -150.f;
	constexpr float IsaFehuIsa_ShockMult  = 1.5f;
	constexpr float FehuRaidhoFehu_VelDelta = 100.f;
	constexpr float FehuRaidhoFehu_LightDelta = 100.f;
	constexpr float IsaRaidhoIsa_VelDelta = 80.f;
	constexpr float IsaRaidhoIsa_TempDelta = -50.f;
	constexpr float RaidhoFehuRaidho_VelDelta = 60.f;
	constexpr float RaidhoFehuRaidho_TempDelta = 40.f;
	constexpr float RaidhoIsaRaidho_VelDelta = 60.f;
	constexpr float RaidhoIsaRaidho_TempDelta = -40.f;
	constexpr float FehuFehuIsa_TempDelta = 200.f;
	constexpr float IsaIsaFehu_TempDelta  = -200.f;
	constexpr float RaidhoRaidhoFehu_VelDelta = 120.f;
	constexpr float RaidhoRaidhoFehu_TempDelta = 30.f;
	constexpr float RaidhoRaidhoIsa_VelDelta  = 120.f;
	constexpr float RaidhoRaidhoIsa_TempDelta  = -30.f;

	// Resonance channel (R1 MVP: accounting/validation only). Canonical values
	// are fixed by the design decision; the rest are balance choices from
	// RESONANCE_MVP_TESTPLAN.md section 1.
	// Resonance is a NON-DEPLETING progression counter (owner decision 2026-11-23):
	// starts at BaseCapacity, grows +1 per rune cast, never decreases, no recovery.
	// Void is the only cast cost. Cast speeds/menu gate on it permanently.
	constexpr float Resonance_BaseCapacity = 10.f;        // CANON: starting resonance
	constexpr float Resonance_RecoveryPerSecond = 5.f;    // vestigial: no channel recovery
	constexpr float Resonance_PracticePerCast = 1.f;      // vestigial: growth is +1/rune
	constexpr float Resonance_MinMagnitudePerRune = 0.1f; // BALANCE (echo of FRune ClampMin)
	constexpr float Resonance_MaxMagnitudePerRune = 10.f; // BALANCE (echo of FRune ClampMax)
	constexpr int32 Resonance_MaxChainLength = 15;        // CANON: structural ceiling; per-caster limit is FRuneCastLimits
	constexpr float Resonance_GrowthExponent = 0.7f;      // CANONICAL (no upper bound)
	constexpr float Resonance_DragonBloodMultiplier = 1.5f; // CANONICAL (temporary +50%)
	// Mirror of the cost exponent in URuneMatrix::CalculateCost (not exported
	// by RuneMatrix.h); ResonanceComponent::DistributeCost uses it so the sum
	// of contributions is identical to CalculateCost.
	constexpr float Resonance_CostExponent = 1.2f;        // BALANCE (mirror of RuneMatrix)

	// Mechanic 2 (void price): casting accumulates persistent void energy
	// on the resonance component (independent 0..10 scale, same bounds as
	// FFieldState::Void). Gain is FLAT per cast - the joule price already
	// scales with magnitude via Cost = sum(M^1.2); overloads pay an extra
	// surcharge. Decay is proportional, time constant VoidDecayTau:
	//   V(t+dt) = (V(t) + gains) * exp(-dt / VoidDecayTau)
	// so sustained casting equilibrates at rate*tau: 1 normal cast/s ->
	// Void 2.0, 1 overload/s -> Void 5.0, hard-clamped at VoidMax = 1000 (LOG-42 granular scale).
	constexpr float Resonance_VoidMax = 1000.0f;            // CANONICAL (user-approved scale LOG-42; mirror of FFieldState::Clamp)
	constexpr float Resonance_VoidGainPerCast = 0.2f;       // BALANCE
	constexpr float Resonance_VoidOverloadSurcharge = 0.3f; // BALANCE
	constexpr float Resonance_VoidDecayTau = 10.0f;         // BALANCE (seconds)
}

UCLASS()
class GAME_API URuneEffects : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	static void ApplyFehu(FFieldState& S, float Magnitude);
	static void ApplyIsa(FFieldState& S, float Magnitude);
	static void ApplyRaidho(FFieldState& S, float Magnitude);
	static void ApplyUruz(FFieldState& S, float Magnitude);
	static void ApplyAnsuz(FFieldState& S, float Magnitude);
	static void ApplyGebo(FFieldState& S, float Magnitude);
	static void ApplyWunjo(FFieldState& S, float Magnitude);
	static void ApplyHagalaz(FFieldState& S, float Magnitude);
	static void ApplyNauthiz(FFieldState& S, float Magnitude);
	static void ApplyPerthro(FFieldState& S, float Magnitude);
	static void ApplyJera(FFieldState& S, float Magnitude);
	static void ApplyEihwaz(FFieldState& S, float Magnitude);
	static void ApplyAlgiz(FFieldState& S, float Magnitude);
	static void ApplySowilo(FFieldState& S, float Magnitude);
	static void ApplyTiwaz(FFieldState& S, float Magnitude);
	static void ApplyBerkana(FFieldState& S, float Magnitude);
	static void ApplyEhwaz(FFieldState& S, float Magnitude);
	static void ApplyMannaz(FFieldState& S, float Magnitude);
	static void ApplyLaguz(FFieldState& S, float Magnitude);
	static void ApplyInguz(FFieldState& S, float Magnitude);
	static void ApplyDagaz(FFieldState& S, float Magnitude);
	static void ApplyOthala(FFieldState& S, float Magnitude);
	static void ApplyWyrd(FFieldState& S, float Magnitude);
	static void ApplyAnaerobic(FFieldState& S, float Magnitude);
	static void ApplyChronos(FFieldState& S, float Magnitude);
	static void ApplyKairos(FFieldState& S, float Magnitude);
	static void ApplyEntropia(FFieldState& S, float Magnitude);
	static void ApplySynthesis(FFieldState& S, float Magnitude);
	static void ApplyAether(FFieldState& S, float Magnitude);
	static void ApplyAnima(FFieldState& S, float Magnitude);
	static void ApplyPhysis(FFieldState& S, float Magnitude);
	static void ApplyLogos(FFieldState& S, float Magnitude);
	static void ApplyChaos(FFieldState& S, float Magnitude);
	static void ApplyCosmos(FFieldState& S, float Magnitude);
	static void ApplyZoe(FFieldState& S, float Magnitude);
	static void ApplyThanatos(FFieldState& S, float Magnitude);
	static void ApplyBalance(FFieldState& S, float Magnitude);
	static void ApplyAntagonia(FFieldState& S, float Magnitude);
	static void ApplyAkasha(FFieldState& S, float Magnitude);
	static void ApplyTheOne(FFieldState& S, float Magnitude);
	static void ApplySpark(FFieldState& S, float Magnitude);
	static void ApplyScale(FFieldState& S, float Magnitude);
	static void ApplyClaw(FFieldState& S, float Magnitude);
	static void ApplyEye(FFieldState& S, float Magnitude);

	static void ApplyRuneById(ERuneId Id, FFieldState& S, float Magnitude);

#if WITH_DEV_AUTOMATION_TESTS
	// CI SEAM ONLY (Mechanic 3): pins the Perthro RNG stream for tests.
	// Compiled out of gameplay builds - gameplay randomness is never seeded.
	static void SetPerthroTestSeed(int32 Seed);
	static void ClearPerthroTestSeed();
#endif
};
