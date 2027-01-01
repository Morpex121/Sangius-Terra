#include "RuneMatrix.h"
#include "RuneEffects.h"
#include "RunePhysicsComponent.h"
#include "RunePhysicsTestItem.h"
#include "RunePhysicsTestRoom.h"
#include "RuneVoxelBlock.h"
#include "HealthComponent.h"
#include "GameFramework/Actor.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

namespace RuneMatrixConstants
{
	constexpr float CostExponent = 1.2f;
	/** MVP healing rule: 1 point of positive LifeForce gain converts to this much health. */
	constexpr float HealPerLifeForce = 100.0f;
}

namespace
{
bool RuneMatrixVecFinite(const FVector& V)
{
	return FMath::IsFinite(V.X) && FMath::IsFinite(V.Y) && FMath::IsFinite(V.Z);
}

bool RuneMatrixStateFinite(const FFieldState& S)
{
	return FMath::IsFinite(S.Temperature) && FMath::IsFinite(S.ThermalShock) &&
		FMath::IsFinite(S.ThermalShockMultiplier) && FMath::IsFinite(S.Charge) &&
		RuneMatrixVecFinite(S.Velocity) && RuneMatrixVecFinite(S.Wind) &&
		RuneMatrixVecFinite(S.MagneticField) && FMath::IsFinite(S.ElectricPotential) &&
		RuneMatrixVecFinite(S.Gravity) && FMath::IsFinite(S.LightFlux) &&
		FMath::IsFinite(S.Entropy) && FMath::IsFinite(S.LifeForce) &&
		FMath::IsFinite(S.DeathForce) && FMath::IsFinite(S.Void) &&
		FMath::IsFinite(S.TimeRate) && FMath::IsFinite(S.Resistance) &&
		FMath::IsFinite(S.Memory) && FMath::IsFinite(S.SpaceDistortion);
}

bool RuneMatrixEnvFinite(const FEnvironmentState& E)
{
	return FMath::IsFinite(E.Humidity) && FMath::IsFinite(E.HeatCapacityOverride) &&
		FMath::IsFinite(E.ConductivityOverride) && FMath::IsFinite(E.DensityKgPerM3) &&
		FMath::IsFinite(E.SpecificHeatJPerKgK) && FMath::IsFinite(E.ConductivityWPerMK) &&
		FMath::IsFinite(E.MaterialBrittleness) && FMath::IsFinite(E.FractureThreshold) &&
		FMath::IsFinite(E.MagicBackground);
}
} // namespace

bool URuneMatrix::TryApplyChain(
	const FRuneChain& Chain, const FFieldState& Initial, const FEnvironmentState& Env,
	FFieldState& OutState)
{
	OutState = Initial;
	if (!Chain.IsValid() || !RuneMatrixStateFinite(Initial) || !RuneMatrixEnvFinite(Env))
		return false;
	for (const FRune& R : Chain.Runes)
		if (!FMath::IsFinite(R.Magnitude) || R.Magnitude <= 0.0f)
			return false;
	FFieldState State = Initial;
	ApplyChainInternal(Chain, State, Env);
	if (!RuneMatrixStateFinite(State))
		return false;
	OutState = State;
	return true;
}

FFieldState URuneMatrix::ApplyChain(
	const FRuneChain& Chain, const FFieldState& Initial, const FEnvironmentState& Env)
{
	FFieldState State = Initial;
	TryApplyChain(Chain, Initial, Env, State);
	return State;
}

void URuneMatrix::ApplyChainInternal(const FRuneChain& Chain, FFieldState& S, const FEnvironmentState& Env)
{
	if (!Chain.IsValid())
	{
		return;
	}

	float PeakTemp = S.Temperature;
	float TroughTemp = S.Temperature;

	for (const FRune& R : Chain.Runes)
	{
		URuneEffects::ApplyRuneById(R.Id, S, R.Magnitude);
		PeakTemp = FMath::Max(PeakTemp, S.Temperature);
		TroughTemp = FMath::Min(TroughTemp, S.Temperature);
	}

	for (int32 Index = 0; Index < Chain.Runes.Num() - 1; ++Index)
	{
		ApplyPairInteraction(Chain.Runes[Index].Id, Chain.Runes[Index + 1].Id, S, Env);
		PeakTemp = FMath::Max(PeakTemp, S.Temperature);
		TroughTemp = FMath::Min(TroughTemp, S.Temperature);
	}

	for (int32 Index = 0; Index < Chain.Runes.Num() - 2; ++Index)
	{
		ApplyTripleInteraction(Chain.Runes[Index].Id, Chain.Runes[Index + 1].Id, Chain.Runes[Index + 2].Id, S, Env);
		PeakTemp = FMath::Max(PeakTemp, S.Temperature);
		TroughTemp = FMath::Min(TroughTemp, S.Temperature);
	}

	if (S.bThermalShockRequested)
	{
		S.ThermalShock = (PeakTemp - TroughTemp) * Env.MaterialBrittleness * S.ThermalShockMultiplier;
		S.bThermalShockRequested = false;
		S.ThermalShockMultiplier = 1.0f;
	}

	S.Clamp();
}

float URuneMatrix::CalculateCost(const FRuneChain& Chain)
{
	if (!Chain.IsValid())
	{
		return 0.0f;
	}

	float Cost = 0.0f;
	for (const FRune& Rune : Chain.Runes)
	{
		Cost += FMath::Pow(Rune.Magnitude, RuneMatrixConstants::CostExponent);
	}
	return Cost;
}

bool URuneMatrix::ShouldFracture(const FFieldState& State, const FEnvironmentState& Env)
{
	return State.ThermalShock > Env.FractureThreshold + KINDA_SMALL_NUMBER;
}

bool URuneMatrix::CastChainAtActor(AActor* Target, const TArray<FRune>& Chain)
{
	return CastChainAtActorDetailed(Target, Chain, FRuneCastContext()).AnyEffect();
}

FRuneCastOutcome URuneMatrix::CastChainAtActorDetailed(
	AActor* Target, const TArray<FRune>& Chain, const FRuneCastContext& Context)
{
	FRuneCastOutcome Outcome;

	if (!IsValid(Target)) { return Outcome; }
	// Temporary indestructible shell (owner playtest 2026-11-23): tagged room
	// walls/floor reject casts so they cannot be fractured into the void.
	if (Target->ActorHasTag(FName(TEXT("Indestructible")))) { return Outcome; }
 if (Target->IsA<ARunePhysicsTestRoom>() && Target->ActorHasTag(TEXT("RuneDedicatedRoomShell")))
 {
  Outcome.bRejected=true;
  return Outcome;
 }

	// SI stand has one budget owner and never executes legacy effects.
	if (ARunePhysicsTestItem* RoomItem = Cast<ARunePhysicsTestItem>(Target))
	{
		return RoomItem->ApplyRoomCast(Chain, Context);
	}

	// Opt-in Step 3B runtime path: exactly one of the two paths ever runs for a cast.
	if (URunePhysicsComponent* Physics = Target->FindComponentByClass<URunePhysicsComponent>())
	{
		return Physics->ApplyCast(Chain, Context);
	}

	// Legacy Step 3A path, unchanged.
	Outcome.bLegacyPath = true;

	UStaticMeshComponent* MeshComp = Target->FindComponentByClass<UStaticMeshComponent>();
	if (!MeshComp) { return Outcome; }

	FEnvironmentState Env;
	UMaterialInterface* Mat = MeshComp->GetMaterial(0);
	if (Mat)
	{
		FString MatName = Mat->GetName();
		if (MatName.Contains(TEXT("Wood")))       { Env.Material = EMaterialType::Wood; }
		else if (MatName.Contains(TEXT("Stone"))) { Env.Material = EMaterialType::Stone; }
		else if (MatName.Contains(TEXT("Metal"))) { Env.Material = EMaterialType::Metal; }
		else if (MatName.Contains(TEXT("Water"))) { Env.Material = EMaterialType::Water; }
	}
	Env.ApplyMaterialDefaults();

	FRuneChain RuneChain;
	RuneChain.Runes = Chain;

	FFieldState Initial;
	FFieldState Result = ApplyChain(RuneChain, Initial, Env);

	const bool bFractured = ShouldFracture(Result, Env);
	bool bAffectedActor = false;

	// Damage path first (existing ThermalShock semantics preserved).
	if (bFractured)
	{
		UHealthComponent* Health = Target->FindComponentByClass<UHealthComponent>();
		if (Health)
		{
			Health->ApplyDamage(Result.ThermalShock);
			UE_LOG(LogTemp, Warning, TEXT("HIT: %s, ThermalShock = %f, Material = %d"),
				*Target->GetName(), Result.ThermalShock, static_cast<int32>(Env.Material));
		}
		else
		{
			Target->SetActorHiddenInGame(true);
			UE_LOG(LogTemp, Warning, TEXT("FRACTURED: %s, ThermalShock = %f, Material = %d"),
				*Target->GetName(), Result.ThermalShock, static_cast<int32>(Env.Material));

			// P5b (2026-09-25 user-retest fix): a plain fractured actor used to
			// simply vanish here - the user-retest defect "block disappears
			// without visible voxels". The legacy destructible-prop branch now
			// also spawns voxel debris through the shared production helper,
			// mirroring what ARuneVoxelBlock does for itself on its own tick.
			// Voxel blocks are excluded: they already carry (hidden) cells and
			// scatter via UpdateVoxelReaction - double debris would duplicate.
			if (!Cast<ARuneVoxelBlock>(Target))
			{
				ARuneVoxelBlock::SpawnFractureDebris(Target, Target->GetWorld());
			}
		}
		bAffectedActor = true;
		Outcome.bDamageApplied = true;
	}

	// Heal path: positive LifeForce gain only; requires a live target with a HealthComponent.
	// Runs after damage so a target killed by ThermalShock is not healed/resurrected.
	UHealthComponent* Health = Target->FindComponentByClass<UHealthComponent>();
	const float LifeForceGain =
		FMath::Max(0.0f, Result.LifeForce - Initial.LifeForce) * RuneMatrixConstants::HealPerLifeForce;
	if (Health && LifeForceGain > KINDA_SMALL_NUMBER)
	{
		const float HealthBefore = Health->GetHealth();
		Health->ApplyHeal(LifeForceGain);
		if (Health->GetHealth() > HealthBefore + KINDA_SMALL_NUMBER)
		{
			UE_LOG(LogTemp, Warning, TEXT("HEAL: %s, LifeForceGain = %f, Health %.1f -> %.1f"),
				*Target->GetName(), LifeForceGain, HealthBefore, Health->GetHealth());
			bAffectedActor = true;
			Outcome.bHealApplied = true;
		}
	}

	if (!bAffectedActor)
	{
		UE_LOG(LogTemp, Log, TEXT("SURVIVED: %s, ThermalShock = %f, Material = %d"),
			*Target->GetName(), Result.ThermalShock, static_cast<int32>(Env.Material));
	}
	return Outcome;
}
void URuneMatrix::ApplyPairInteraction(ERuneId A, ERuneId B, FFieldState& S, const FEnvironmentState& Env)
{
	if ((A == ERuneId::Fehu && B == ERuneId::Uruz) ||
		(A == ERuneId::Uruz && B == ERuneId::Fehu))
	{
		S.Temperature += RuneTuning::PairFehuUruz_Temperature;
		S.LifeForce += RuneTuning::PairFehuUruz_LifeForce;
		return;
	}

	if ((A == ERuneId::Fehu && B == ERuneId::Ansuz) ||
		(A == ERuneId::Ansuz && B == ERuneId::Fehu))
	{
		S.Temperature += RuneTuning::PairFehuAnsuz_Temperature;
		S.Memory += RuneTuning::PairFehuAnsuz_Memory;
		return;
	}

	if ((A == ERuneId::Fehu && B == ERuneId::Gebo) ||
		(A == ERuneId::Gebo && B == ERuneId::Fehu))
	{
		S.Temperature += RuneTuning::PairFehuGebo_Temperature;
		S.LifeForce += RuneTuning::PairFehuGebo_LifeForce;
		S.Entropy += RuneTuning::PairFehuGebo_Entropy;
		return;
	}

	if ((A == ERuneId::Fehu && B == ERuneId::Wunjo) ||
		(A == ERuneId::Wunjo && B == ERuneId::Fehu))
	{
		S.Temperature += RuneTuning::PairFehuWunjo_Temperature;
		S.LifeForce += RuneTuning::PairFehuWunjo_LifeForce;
		S.Entropy += RuneTuning::PairFehuWunjo_Entropy;
		return;
	}

	if ((A == ERuneId::Fehu && B == ERuneId::Hagalaz) ||
		(A == ERuneId::Hagalaz && B == ERuneId::Fehu))
	{
		S.Temperature += RuneTuning::PairFehuHagalaz_Temperature;
		S.Entropy += RuneTuning::PairFehuHagalaz_Entropy;
		S.Memory += RuneTuning::PairFehuHagalaz_Memory;
		return;
	}

	if ((A == ERuneId::Fehu && B == ERuneId::Nauthiz) ||
		(A == ERuneId::Nauthiz && B == ERuneId::Fehu))
	{
		S.Temperature += RuneTuning::PairFehuNauthiz_Temperature;
		S.LifeForce += RuneTuning::PairFehuNauthiz_LifeForce;
		S.Entropy += RuneTuning::PairFehuNauthiz_Entropy;
		return;
	}

	if ((A == ERuneId::Fehu && B == ERuneId::Perthro) ||
		(A == ERuneId::Perthro && B == ERuneId::Fehu))
	{
		S.Temperature += RuneTuning::PairFehuPerthro_Temperature;
		S.Entropy += RuneTuning::PairFehuPerthro_Entropy;
		S.Memory += RuneTuning::PairFehuPerthro_Memory;
		return;
	}

	if ((A == ERuneId::Isa && B == ERuneId::Uruz) ||
		(A == ERuneId::Uruz && B == ERuneId::Isa))
	{
		S.Temperature += RuneTuning::PairIsaUruz_Temperature;
		S.LifeForce += RuneTuning::PairIsaUruz_LifeForce;
		S.Entropy += RuneTuning::PairIsaUruz_Entropy;
		return;
	}

	if ((A == ERuneId::Isa && B == ERuneId::Ansuz) ||
		(A == ERuneId::Ansuz && B == ERuneId::Isa))
	{
		S.Temperature += RuneTuning::PairIsaAnsuz_Temperature;
		S.Entropy += RuneTuning::PairIsaAnsuz_Entropy;
		S.Memory += RuneTuning::PairIsaAnsuz_Memory;
		return;
	}

	if ((A == ERuneId::Isa && B == ERuneId::Gebo) ||
		(A == ERuneId::Gebo && B == ERuneId::Isa))
	{
		S.Temperature += RuneTuning::PairIsaGebo_Temperature;
		S.LifeForce += RuneTuning::PairIsaGebo_LifeForce;
		S.Entropy += RuneTuning::PairIsaGebo_Entropy;
		return;
	}

	if ((A == ERuneId::Isa && B == ERuneId::Wunjo) ||
		(A == ERuneId::Wunjo && B == ERuneId::Isa))
	{
		S.Temperature += RuneTuning::PairIsaWunjo_Temperature;
		S.LifeForce += RuneTuning::PairIsaWunjo_LifeForce;
		S.Entropy += RuneTuning::PairIsaWunjo_Entropy;
		return;
	}

	if ((A == ERuneId::Isa && B == ERuneId::Hagalaz) ||
		(A == ERuneId::Hagalaz && B == ERuneId::Isa))
	{
		S.Temperature += RuneTuning::PairIsaHagalaz_Temperature;
		S.LifeForce += RuneTuning::PairIsaHagalaz_LifeForce;
		S.Entropy += RuneTuning::PairIsaHagalaz_Entropy;
		return;
	}

	if ((A == ERuneId::Isa && B == ERuneId::Nauthiz) ||
		(A == ERuneId::Nauthiz && B == ERuneId::Isa))
	{
		S.Temperature += RuneTuning::PairIsaNauthiz_Temperature;
		S.LifeForce += RuneTuning::PairIsaNauthiz_LifeForce;
		S.Entropy += RuneTuning::PairIsaNauthiz_Entropy;
		S.Memory += RuneTuning::PairIsaNauthiz_Memory;
		return;
	}

	if ((A == ERuneId::Isa && B == ERuneId::Perthro) ||
		(A == ERuneId::Perthro && B == ERuneId::Isa))
	{
		S.Temperature += RuneTuning::PairIsaPerthro_Temperature;
		S.Entropy += RuneTuning::PairIsaPerthro_Entropy;
		S.Memory += RuneTuning::PairIsaPerthro_Memory;
		return;
	}

	if ((A == ERuneId::Raidho && B == ERuneId::Uruz) ||
		(A == ERuneId::Uruz && B == ERuneId::Raidho))
	{
		S.Temperature += RuneTuning::PairRaidhoUruz_Temperature;
		S.LifeForce += RuneTuning::PairRaidhoUruz_LifeForce;
		S.Entropy += RuneTuning::PairRaidhoUruz_Entropy;
		return;
	}

	if ((A == ERuneId::Raidho && B == ERuneId::Ansuz) ||
		(A == ERuneId::Ansuz && B == ERuneId::Raidho))
	{
		S.Entropy += RuneTuning::PairRaidhoAnsuz_Entropy;
		S.Memory += RuneTuning::PairRaidhoAnsuz_Memory;
		return;
	}

	if ((A == ERuneId::Raidho && B == ERuneId::Gebo) ||
		(A == ERuneId::Gebo && B == ERuneId::Raidho))
	{
		S.LifeForce += RuneTuning::PairRaidhoGebo_LifeForce;
		S.Entropy += RuneTuning::PairRaidhoGebo_Entropy;
		S.Memory += RuneTuning::PairRaidhoGebo_Memory;
		return;
	}

	if ((A == ERuneId::Raidho && B == ERuneId::Wunjo) ||
		(A == ERuneId::Wunjo && B == ERuneId::Raidho))
	{
		S.LifeForce += RuneTuning::PairRaidhoWunjo_LifeForce;
		S.Entropy += RuneTuning::PairRaidhoWunjo_Entropy;
		S.Memory += RuneTuning::PairRaidhoWunjo_Memory;
		return;
	}

	if ((A == ERuneId::Raidho && B == ERuneId::Hagalaz) ||
		(A == ERuneId::Hagalaz && B == ERuneId::Raidho))
	{
		S.Temperature += RuneTuning::PairRaidhoHagalaz_Temperature;
		S.LifeForce += RuneTuning::PairRaidhoHagalaz_LifeForce;
		S.Entropy += RuneTuning::PairRaidhoHagalaz_Entropy;
		S.Memory += RuneTuning::PairRaidhoHagalaz_Memory;
		return;
	}

	if ((A == ERuneId::Raidho && B == ERuneId::Nauthiz) ||
		(A == ERuneId::Nauthiz && B == ERuneId::Raidho))
	{
		S.LifeForce += RuneTuning::PairRaidhoNauthiz_LifeForce;
		S.Entropy += RuneTuning::PairRaidhoNauthiz_Entropy;
		S.Memory += RuneTuning::PairRaidhoNauthiz_Memory;
		return;
	}

	if ((A == ERuneId::Raidho && B == ERuneId::Perthro) ||
		(A == ERuneId::Perthro && B == ERuneId::Raidho))
	{
		S.LifeForce += RuneTuning::PairRaidhoPerthro_LifeForce;
		S.Entropy += RuneTuning::PairRaidhoPerthro_Entropy;
		S.Memory += RuneTuning::PairRaidhoPerthro_Memory;
		return;
	}

	if (A == ERuneId::Fehu && B == ERuneId::Fehu)
	{
		S.Temperature += RuneTuning::PairFehuFehu_Temperature;
		S.LightFlux += RuneTuning::PairFehuFehu_LightFlux;
		return;
	}

	if (A == ERuneId::Isa && B == ERuneId::Isa)
	{
		S.Temperature += RuneTuning::PairIsaIsa_Temperature;
		S.Entropy += RuneTuning::PairIsaIsa_Entropy;
		return;
	}

	if (A == ERuneId::Uruz && B == ERuneId::Uruz)
	{
		S.LifeForce += RuneTuning::PairUruzUruz_LifeForce;
		return;
	}

	if ((A == ERuneId::Uruz && B == ERuneId::Ansuz) ||
		(A == ERuneId::Ansuz && B == ERuneId::Uruz))
	{
		S.LifeForce += RuneTuning::PairUruzAnsuz_LifeForce;
		S.Memory += RuneTuning::PairUruzAnsuz_Memory;
		return;
	}

	if ((A == ERuneId::Uruz && B == ERuneId::Gebo) ||
		(A == ERuneId::Gebo && B == ERuneId::Uruz))
	{
		S.LifeForce += RuneTuning::PairUruzGebo_LifeForce;
		S.Resistance += RuneTuning::PairUruzGebo_Resistance;
		S.Gravity.Z += RuneTuning::PairUruzGebo_GravityZ;
		return;
	}

	if ((A == ERuneId::Uruz && B == ERuneId::Wunjo) ||
		(A == ERuneId::Wunjo && B == ERuneId::Uruz))
	{
		S.LifeForce += RuneTuning::PairUruzWunjo_LifeForce;
		S.Entropy += RuneTuning::PairUruzWunjo_Entropy;
		return;
	}

	if ((A == ERuneId::Uruz && B == ERuneId::Hagalaz) ||
		(A == ERuneId::Hagalaz && B == ERuneId::Uruz))
	{
		S.LifeForce += RuneTuning::PairUruzHagalaz_LifeForce;
		S.Entropy += RuneTuning::PairUruzHagalaz_Entropy;
		return;
	}

	if ((A == ERuneId::Uruz && B == ERuneId::Nauthiz) ||
		(A == ERuneId::Nauthiz && B == ERuneId::Uruz))
	{
		S.Resistance += RuneTuning::PairUruzNauthiz_Resistance;
		S.LifeForce += RuneTuning::PairUruzNauthiz_LifeForce;
		return;
	}

	if ((A == ERuneId::Uruz && B == ERuneId::Perthro) ||
		(A == ERuneId::Perthro && B == ERuneId::Uruz))
	{
		S.LifeForce += RuneTuning::PairUruzPerthro_LifeForce;
		S.Entropy += RuneTuning::PairUruzPerthro_Entropy;
		S.Memory += RuneTuning::PairUruzPerthro_Memory;
		return;
	}

	if (A == ERuneId::Ansuz && B == ERuneId::Ansuz)
	{
		S.Memory += RuneTuning::PairAnsuzAnsuz_Memory;
		return;
	}

	if ((A == ERuneId::Ansuz && B == ERuneId::Gebo) ||
		(A == ERuneId::Gebo && B == ERuneId::Ansuz))
	{
		S.Memory += RuneTuning::PairAnsuzGebo_Memory;
		S.Gravity.Z += RuneTuning::PairAnsuzGebo_GravityZ;
		return;
	}

	if ((A == ERuneId::Ansuz && B == ERuneId::Wunjo) ||
		(A == ERuneId::Wunjo && B == ERuneId::Ansuz))
	{
		S.Memory += RuneTuning::PairAnsuzWunjo_Memory;
		S.Entropy += RuneTuning::PairAnsuzWunjo_Entropy;
		return;
	}

	if ((A == ERuneId::Ansuz && B == ERuneId::Hagalaz) ||
		(A == ERuneId::Hagalaz && B == ERuneId::Ansuz))
	{
		S.Memory += RuneTuning::PairAnsuzHagalaz_Memory;
		S.Entropy += RuneTuning::PairAnsuzHagalaz_Entropy;
		return;
	}

	if ((A == ERuneId::Ansuz && B == ERuneId::Nauthiz) ||
		(A == ERuneId::Nauthiz && B == ERuneId::Ansuz))
	{
		S.Memory += RuneTuning::PairAnsuzNauthiz_Memory;
		S.Resistance += RuneTuning::PairAnsuzNauthiz_Resistance;
		return;
	}

	if ((A == ERuneId::Ansuz && B == ERuneId::Perthro) ||
		(A == ERuneId::Perthro && B == ERuneId::Ansuz))
	{
		S.Memory += RuneTuning::PairAnsuzPerthro_Memory;
		S.Entropy += RuneTuning::PairAnsuzPerthro_Entropy;
		return;
	}

	if (A == ERuneId::Gebo && B == ERuneId::Gebo)
	{
		S.Gravity.Z += RuneTuning::PairGeboGebo_GravityZ;
		return;
	}

	if ((A == ERuneId::Gebo && B == ERuneId::Wunjo) ||
		(A == ERuneId::Wunjo && B == ERuneId::Gebo))
	{
		S.Gravity.Z += RuneTuning::PairGeboWunjo_GravityZ;
		S.Entropy += RuneTuning::PairGeboWunjo_Entropy;
		return;
	}

	if ((A == ERuneId::Gebo && B == ERuneId::Hagalaz) ||
		(A == ERuneId::Hagalaz && B == ERuneId::Gebo))
	{
		S.Gravity.Z += RuneTuning::PairGeboHagalaz_GravityZ;
		S.Velocity += FVector(RuneTuning::PairGeboHagalaz_VelocityX, 0.0, 0.0);
		S.Entropy += RuneTuning::PairGeboHagalaz_Entropy;
		return;
	}

	if ((A == ERuneId::Gebo && B == ERuneId::Nauthiz) ||
		(A == ERuneId::Nauthiz && B == ERuneId::Gebo))
	{
		S.Gravity.Z += RuneTuning::PairGeboNauthiz_GravityZ;
		S.Resistance += RuneTuning::PairGeboNauthiz_Resistance;
		return;
	}

	if ((A == ERuneId::Gebo && B == ERuneId::Perthro) ||
		(A == ERuneId::Perthro && B == ERuneId::Gebo))
	{
		S.Gravity.Z += RuneTuning::PairGeboPerthro_GravityZ;
		S.Entropy += RuneTuning::PairGeboPerthro_Entropy;
		S.Memory += RuneTuning::PairGeboPerthro_Memory;
		return;
	}

	if (A == ERuneId::Wunjo && B == ERuneId::Wunjo)
	{
		S.Entropy += RuneTuning::PairWunjoWunjo_Entropy;
		S.LightFlux += RuneTuning::PairWunjoWunjo_LightFlux;
		return;
	}

	if ((A == ERuneId::Wunjo && B == ERuneId::Hagalaz) ||
		(A == ERuneId::Hagalaz && B == ERuneId::Wunjo))
	{
		S.Entropy += RuneTuning::PairWunjoHagalaz_Entropy;
		S.LightFlux += RuneTuning::PairWunjoHagalaz_LightFlux;
		return;
	}

	if ((A == ERuneId::Wunjo && B == ERuneId::Nauthiz) ||
		(A == ERuneId::Nauthiz && B == ERuneId::Wunjo))
	{
		S.Entropy += RuneTuning::PairWunjoNauthiz_Entropy;
		S.Resistance += RuneTuning::PairWunjoNauthiz_Resistance;
		return;
	}

	if ((A == ERuneId::Wunjo && B == ERuneId::Perthro) ||
		(A == ERuneId::Perthro && B == ERuneId::Wunjo))
	{
		S.Entropy += RuneTuning::PairWunjoPerthro_Entropy;
		S.Memory += RuneTuning::PairWunjoPerthro_Memory;
		return;
	}

	if (A == ERuneId::Hagalaz && B == ERuneId::Hagalaz)
	{
		S.Entropy += RuneTuning::PairHagalazHagalaz_Entropy;
		S.Velocity += FVector(RuneTuning::PairHagalazHagalaz_VelocityX, 0.0, 0.0);
		return;
	}

	if ((A == ERuneId::Hagalaz && B == ERuneId::Nauthiz) ||
		(A == ERuneId::Nauthiz && B == ERuneId::Hagalaz))
	{
		S.Entropy += RuneTuning::PairHagalazNauthiz_Entropy;
		S.Resistance += RuneTuning::PairHagalazNauthiz_Resistance;
		return;
	}

	if ((A == ERuneId::Hagalaz && B == ERuneId::Perthro) ||
		(A == ERuneId::Perthro && B == ERuneId::Hagalaz))
	{
		S.Entropy += RuneTuning::PairHagalazPerthro_Entropy;
		S.Velocity += FVector(RuneTuning::PairHagalazPerthro_VelocityX, 0.0, 0.0);
		S.Memory += RuneTuning::PairHagalazPerthro_Memory;
		return;
	}

	if (A == ERuneId::Nauthiz && B == ERuneId::Nauthiz)
	{
		S.Resistance += RuneTuning::PairNauthizNauthiz_Resistance;
		return;
	}

	if ((A == ERuneId::Nauthiz && B == ERuneId::Perthro) ||
		(A == ERuneId::Perthro && B == ERuneId::Nauthiz))
	{
		S.Resistance += RuneTuning::PairNauthizPerthro_Resistance;
		S.Entropy += RuneTuning::PairNauthizPerthro_Entropy;
		S.Memory += RuneTuning::PairNauthizPerthro_Memory;
		return;
	}

	if (A == ERuneId::Perthro && B == ERuneId::Perthro)
	{
		S.Memory += RuneTuning::PairPerthroPerthro_Memory;
		S.Entropy += RuneTuning::PairPerthroPerthro_Entropy;
		return;
	}

	switch (A)
	{
	case ERuneId::Fehu:
		switch (B)
		{
		case ERuneId::Isa:
			S.bThermalShockRequested = true;
			break;
		case ERuneId::Raidho:
			S.Temperature += RuneTuning::FehuRaidho_TempDelta;
			S.Velocity += FVector(RuneTuning::FehuRaidho_VelDelta, 0.0, 0.0);
			break;
		default:
			break;
		}
		break;
	case ERuneId::Isa:
		switch (B)
		{
		case ERuneId::Fehu:
			S.bThermalShockRequested = true;
			break;
		case ERuneId::Raidho:
			S.Temperature += RuneTuning::IsaRaidho_TempDelta;
			S.Velocity += FVector(RuneTuning::IsaRaidho_VelDelta, 0.0, 0.0);
			break;
		default:
			break;
		}
		break;
	case ERuneId::Raidho:
		switch (B)
		{
		case ERuneId::Fehu:
			S.Temperature += RuneTuning::RaidhoFehu_TempDelta;
			S.Velocity += FVector(RuneTuning::RaidhoFehu_VelDelta, 0.0, 0.0);
			break;
		case ERuneId::Isa:
			S.Temperature += RuneTuning::RaidhoIsa_TempDelta;
			S.Velocity += FVector(RuneTuning::RaidhoIsa_VelDelta, 0.0, 0.0);
			break;
		case ERuneId::Raidho:
			S.Velocity += FVector(RuneTuning::RaidhoRaidho_VelDelta, 0.0, 0.0);
			break;
		default:
			break;
		}
		break;
	default:
		break;
	}
}

void URuneMatrix::ApplyTripleInteraction(ERuneId A, ERuneId B, ERuneId C, FFieldState& S, const FEnvironmentState& Env)
{
	switch (A)
	{
	case ERuneId::Fehu:
		switch (B)
		{
		case ERuneId::Fehu:
			switch (C)
			{
			case ERuneId::Isa:
				S.Temperature += RuneTuning::FehuFehuIsa_TempDelta;
				break;
			default:
				break;
			}
			break;
		case ERuneId::Isa:
			switch (C)
			{
			case ERuneId::Fehu:
				S.Temperature += RuneTuning::FehuIsaFehu_TempDelta;
				S.ThermalShockMultiplier = RuneTuning::FehuIsaFehu_ShockMult;
				break;
			default:
				break;
			}
			break;
		case ERuneId::Raidho:
			switch (C)
			{
			case ERuneId::Fehu:
				S.Velocity += FVector(RuneTuning::FehuRaidhoFehu_VelDelta, 0.0, 0.0);
				S.LightFlux += RuneTuning::FehuRaidhoFehu_LightDelta;
				break;
			default:
				break;
			}
			break;
		default:
			break;
		}
		break;
	case ERuneId::Isa:
		switch (B)
		{
		case ERuneId::Fehu:
			switch (C)
			{
			case ERuneId::Isa:
				S.Temperature += RuneTuning::IsaFehuIsa_TempDelta;
				S.ThermalShockMultiplier = RuneTuning::IsaFehuIsa_ShockMult;
				break;
			default:
				break;
			}
			break;
		case ERuneId::Isa:
			switch (C)
			{
			case ERuneId::Fehu:
				S.Temperature += RuneTuning::IsaIsaFehu_TempDelta;
				break;
			default:
				break;
			}
			break;
		case ERuneId::Raidho:
			switch (C)
			{
			case ERuneId::Isa:
				S.Velocity += FVector(RuneTuning::IsaRaidhoIsa_VelDelta, 0.0, 0.0);
				S.Temperature += RuneTuning::IsaRaidhoIsa_TempDelta;
				break;
			default:
				break;
			}
			break;
		default:
			break;
		}
		break;
	case ERuneId::Raidho:
		switch (B)
		{
		case ERuneId::Fehu:
			switch (C)
			{
			case ERuneId::Raidho:
				S.Velocity += FVector(RuneTuning::RaidhoFehuRaidho_VelDelta, 0.0, 0.0);
				S.Temperature += RuneTuning::RaidhoFehuRaidho_TempDelta;
				break;
			default:
				break;
			}
			break;
		case ERuneId::Isa:
			switch (C)
			{
			case ERuneId::Raidho:
				S.Velocity += FVector(RuneTuning::RaidhoIsaRaidho_VelDelta, 0.0, 0.0);
				S.Temperature += RuneTuning::RaidhoIsaRaidho_TempDelta;
				break;
			default:
				break;
			}
			break;
		case ERuneId::Raidho:
			switch (C)
			{
			case ERuneId::Fehu:
				S.Velocity += FVector(RuneTuning::RaidhoRaidhoFehu_VelDelta, 0.0, 0.0);
				S.Temperature += RuneTuning::RaidhoRaidhoFehu_TempDelta;
				break;
			case ERuneId::Isa:
				S.Velocity += FVector(RuneTuning::RaidhoRaidhoIsa_VelDelta, 0.0, 0.0);
				S.Temperature += RuneTuning::RaidhoRaidhoIsa_TempDelta;
				break;
			default:
				break;
			}
			break;
		default:
			break;
		}
		break;
	default:
		break;
	}
}

// Static proof of the playable value range. RuneTypes.h defines ERuneId with
// Fehu as the first enumerator and Eye as the last real entry; the compiler
// appends the auto-generated ERuneId_MAX marker after Eye. The asserts below
// pin down the assumptions used by IsPlayableRuneIndex's value-range filter.
static_assert(static_cast<int64>(ERuneId::Fehu) == 0,
	"ERuneId::Fehu is expected to be the lowest playable rune value (see RuneTypes.h).");
static_assert(static_cast<int64>(ERuneId::Eye) > static_cast<int64>(ERuneId::Fehu),
	"ERuneId::Eye is expected to be the highest playable rune value (see RuneTypes.h).");

static bool IsPlayableRuneIndex(const UEnum* Enum, int32 Index)
{
	// Guard against an invalid enum pointer or an out-of-range index before
	// reading any entry.
	if (!Enum || Index < 0 || Index >= Enum->NumEnums())
	{
		return false;
	}

	// Value-range filter, active in ALL build configurations: accept only the real
	// ERuneId values Fehu..Eye. Auto-generated markers such as ERuneId_MAX carry a
	// value above Eye and are rejected here regardless of their name or list position.
	const int64 Value = Enum->GetValueByIndex(Index);
	if (Value < static_cast<int64>(ERuneId::Fehu) || Value > static_cast<int64>(ERuneId::Eye))
	{
		return false;
	}

#if WITH_METADATA
	// Metadata-enabled builds (editor): reject entries explicitly marked Hidden via
	// UMETA(Hidden). LIMITATION: UEnum::HasMetaData is compiled only under WITH_METADATA,
	// so this Hidden check does NOT exist in non-editor builds without metadata; the
	// value-range filter above still applies in every configuration. Statically, the
	// current ERuneId in RuneTypes.h uses only UMETA(DisplayName) on every entry and
	// contains no Hidden metadata, so this check is a defensive no-op for the existing
	// enum and cannot be exercised by the runtime tests.
	if (Enum->HasMetaData(TEXT("Hidden"), Index))
	{
		return false;
	}
#endif

	// Defensive name check: the auto-generated "<EnumName>_MAX" marker is already
	// rejected by the value-range filter; kept as belt-and-suspenders.
	if (Enum->GetNameStringByIndex(Index).EndsWith(TEXT("_MAX")))
	{
		return false;
	}

	return true;
}

static bool ParseRuneName(const FString& In, ERuneId& Out)
{
	const UEnum* Enum = StaticEnum<ERuneId>();
	for (int32 i = 0; i < Enum->NumEnums(); ++i)
	{
		if (!IsPlayableRuneIndex(Enum, i)) { continue; }
		if (In.Equals(Enum->GetNameStringByIndex(i), ESearchCase::IgnoreCase))
		{
			Out = static_cast<ERuneId>(Enum->GetValueByIndex(i));
			return true;
		}
	}
	return false;
}

static bool BuildRuneChainFromArgs(const TArray<FString>& Args, int32 FirstRuneArg, const TCHAR* CmdName, TArray<FRune>& OutChain, FString& OutNames)
{
	// Validate the chain length BEFORE building anything, so bad input never
	// reaches ApplyChain/CastChainAtActor.
	const int32 NumRuneArgs = Args.Num() - FirstRuneArg;
	if (NumRuneArgs < 1 || NumRuneArgs > 5)
	{
		UE_LOG(LogTemp, Warning, TEXT("%s: chain must contain 1 to 5 runes, got %d"), CmdName, NumRuneArgs);
		return false;
	}

	OutChain.Reset();
	OutNames.Reset();
	for (int32 i = FirstRuneArg; i < Args.Num(); ++i)
	{
		ERuneId Id;
		if (!ParseRuneName(Args[i], Id))
		{
			FString Supported;
			const UEnum* Enum = StaticEnum<ERuneId>();
			for (int32 e = 0; e < Enum->NumEnums(); ++e)
			{
				if (!IsPlayableRuneIndex(Enum, e)) { continue; }
				if (!Supported.IsEmpty()) { Supported += TEXT(" "); }
				Supported += Enum->GetNameStringByIndex(e);
			}
			UE_LOG(LogTemp, Warning, TEXT("%s: unknown rune '%s'. Supported runes: %s"), CmdName, *Args[i], *Supported);
			return false;
		}
		FRune R;
		R.Id = Id;
		R.Magnitude = 1.0f;
		OutChain.Add(R);
		if (i > FirstRuneArg) { OutNames += TEXT(" "); }
		OutNames += Args[i];
	}
	return true;
}

static FAutoConsoleCommandWithWorldAndArgs GCastRuneCommand(
	TEXT("CastRune"),
	TEXT("Cast a rune chain on the first actor whose material name contains the argument. Usage: CastRune Stone [Rune ...]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda(
		[](const TArray<FString>& Args, UWorld* World)
		{
			if (!World) { return; }
			if (Args.Num() < 1) { UE_LOG(LogTemp, Warning, TEXT("CastRune: no material name. Usage: CastRune Stone [Rune ...]")); return; }

			FString TargetName = Args[0];

			TArray<FRune> Chain;
			FString ChainNames;
			if (Args.Num() > 1)
			{
				if (!BuildRuneChainFromArgs(Args, 1, TEXT("CastRune"), Chain, ChainNames)) { return; }
			}
			else
			{
				FRune Fehu;   Fehu.Id = ERuneId::Fehu;   Fehu.Magnitude = 1.0f;
				FRune Isa;    Isa.Id  = ERuneId::Isa;    Isa.Magnitude  = 1.0f;
				Chain = { Fehu, Isa };
				ChainNames = TEXT("Fehu Isa");
			}

			for (TActorIterator<AActor> It(World); It; ++It)
			{
				AActor* Actor = *It;
				UStaticMeshComponent* MeshComp = Actor->FindComponentByClass<UStaticMeshComponent>();
				if (!MeshComp) { continue; }
				UMaterialInterface* Mat = MeshComp->GetMaterial(0);
				if (!Mat) { continue; }
				if (!Mat->GetName().Contains(TargetName)) { continue; }

				UE_LOG(LogTemp, Warning, TEXT("CastRune: chain [%s] -> %s"), *ChainNames, *Actor->GetName());

				URuneMatrix::CastChainAtActor(Actor, Chain);
				return;
			}

			UE_LOG(LogTemp, Warning, TEXT("CastRune: no actor with material containing '%s'"), *TargetName);
		})
);

static FAutoConsoleCommandWithWorldAndArgs GPreviewChainCommand(
	TEXT("PreviewChain"),
	TEXT("Compute the field state of a rune chain without targeting any actor. Usage: PreviewChain Fehu Isa Fehu"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda(
		[](const TArray<FString>& Args, UWorld* World)
		{
			TArray<FRune> Chain;
			FString ChainNames;
			if (!BuildRuneChainFromArgs(Args, 0, TEXT("PreviewChain"), Chain, ChainNames)) { return; }

			FRuneChain RuneChain;
			RuneChain.Runes = Chain;

			FFieldState Initial;
			FEnvironmentState Env;
			Env.Material = EMaterialType::Stone;
			Env.ApplyMaterialDefaults();

			FFieldState Result = URuneMatrix::ApplyChain(RuneChain, Initial, Env);

			UE_LOG(LogTemp, Warning, TEXT("PreviewChain: Runes=[%s] T=%.2f Shock=%.2f L=%.2f V=(%.1f,%.1f,%.1f) E=%.3f Life=%.3f Death=%.3f Charge=%.2f Mem=%.3f Void=%.3f Time=%.2f GravZ=%.2f Space=%.3f Resist=%.3f"),
				*ChainNames,
				Result.Temperature, Result.ThermalShock, Result.LightFlux,
				Result.Velocity.X, Result.Velocity.Y, Result.Velocity.Z,
				Result.Entropy, Result.LifeForce, Result.DeathForce, Result.Charge,
				Result.Memory, Result.Void, Result.TimeRate, Result.Gravity.Z,
				Result.SpaceDistortion, Result.Resistance);
		})
);
