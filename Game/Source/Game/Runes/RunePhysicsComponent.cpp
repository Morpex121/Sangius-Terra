#include "RunePhysicsComponent.h"
#include "RuneEffectSolver.h"
#include "RuneVoxelBlock.h"
#include "RunePhysicsWorldSubsystem.h"
#include "ResonanceComponent.h"
#include "HealthComponent.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "../Physics/EMTuning.h"
#include "../Physics/ChemTuning.h"

URunePhysicsComponent::URunePhysicsComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	LightningMaterialHandle = OnLightningDischarge.AddUObject(this, &URunePhysicsComponent::HandleMaterialLightning);
}

FVector URunePhysicsComponent::ComputeLorentzForce(float Charge, const FVector& Velocity, const FVector& MagneticField)
{
	return Charge * FVector::CrossProduct(Velocity, MagneticField);
}

void URunePhysicsComponent::BeginPlay()
{
	Super::BeginPlay();
	Profile = FRunePhysicsProfile::FromMaterial(Profile.Material, Profile.Humidity);
	OwnerCharacter = Cast<ACharacter>(GetOwner());
	if (UWorld* World = GetWorld())
	{
		if (URunePhysicsWorldSubsystem* Coordinator = World->GetSubsystem<URunePhysicsWorldSubsystem>())
			Coordinator->RegisterComponent(this);
	}
}

void URunePhysicsComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	OnLightningDischarge.Remove(LightningMaterialHandle);
	if (UWorld* World = GetWorld())
	{
		if (URunePhysicsWorldSubsystem* Coordinator = World->GetSubsystem<URunePhysicsWorldSubsystem>())
			Coordinator->UnregisterComponent(this);
	}
	OwnerCharacter = nullptr;
	SimulatingPrimitive = nullptr;
	Super::EndPlay(Reason);
}

void URunePhysicsComponent::SetProfileFromMaterial(EMaterialType Material, float Humidity)
{
	Profile = FRunePhysicsProfile::FromMaterial(Material, Humidity);
}

URunePhysicsComponent* URunePhysicsComponent::AddToActor(AActor* Target, EMaterialType Material, float Humidity)
{
	if (!IsValid(Target)) return nullptr;
	URunePhysicsComponent* Comp = NewObject<URunePhysicsComponent>(Target);
	if (!Comp) return nullptr;
	Target->AddInstanceComponent(Comp);
	Comp->RegisterComponent();
	Comp->SetProfileFromMaterial(Material, Humidity);
	return Comp;
}

bool URunePhysicsComponent::ApplyCastBool(const TArray<FRune>& Chain, const FRuneCastContext& Context)
{
	return ApplyCast(Chain, Context).AnyEffect();
}

FRuneCastOutcome URunePhysicsComponent::ApplyCast(const TArray<FRune>& Chain, const FRuneCastContext& Context)
{
	FRuneCastOutcome Outcome;
	if (AActor* Owner = GetOwner())
		if (Owner->HasNetOwner() && !Owner->HasAuthority()) return Outcome;
	FRuneEffectPackage Package = URuneEffectSolver::BuildEffectPackage(
		Chain, Profile.ToEnvironmentState(), Context.CastDirection, ActiveResistance);
	if (!Package.bValid)
	{
		Outcome.bRejected = true;
		return Outcome;
	}
	for (const FRune& Rune : Chain)
		if (Rune.Id == ERuneId::Gebo) NotifyGeboCast();
	LastCastEnergyDiagnostics.Begin(Temperature, StoredCharge, Package.TemperatureDelta, Package.ChargeDelta);
	if (Package.bFractured || Package.bHasThermalShock) ApplyThermalShock(Package.ThermalShock, Outcome);
	const UHealthComponent* Health = GetOwner()->FindComponentByClass<UHealthComponent>();
	if (!(Health && Health->IsDead()))
	{
		if (Package.bHasHeal) ApplyHeal(Package.HealAmount, Outcome);
		if (Package.bHasKinetics) ApplyKinetics(Package.VelocityDelta, Context, Outcome);
		if (Package.bHasHeat)
		{
			Temperature = FMath::Clamp(Temperature + Package.TemperatureDelta, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
			Outcome.bStateChangeApplied = true;
		}
		if (Package.bHasCharge)
		{
			StoredCharge = FMath::Clamp(StoredCharge + Package.ChargeDelta,
				-RunePhysicsTuning::ChargeMax, RunePhysicsTuning::ChargeMax);
			Outcome.bStateChangeApplied = true;
		}
		if (Package.bHasGravity) ApplyGravityStatus(Package.GravityDelta, Outcome);
		if (Package.bHasResistance)
		{
			ActiveResistance = FMath::Min(RunePhysicsTuning::ResistanceMax,
				FMath::Max(ActiveResistance, Package.ResistanceGain));
			ResistanceTimeRemaining = Package.ResistanceGain > KINDA_SMALL_NUMBER
				? RunePhysicsTuning::ResistanceDurationSeconds : ResistanceTimeRemaining;
			Outcome.bStateChangeApplied = true;
		}
	}
	LastCastEnergyDiagnostics.Complete(Temperature, StoredCharge);
	if (HasPhysicalActivity()) bAsleep = false;
	return Outcome;
}

void URunePhysicsComponent::ApplyThermalShock(float AttenuatedShock, FRuneCastOutcome& Outcome)
{
	AActor* Owner = GetOwner();
	UHealthComponent* Health = Owner ? Owner->FindComponentByClass<UHealthComponent>() : nullptr;
	const bool bFractured = AttenuatedShock > Profile.FractureThreshold + KINDA_SMALL_NUMBER;
	if (Health)
	{
		Health->ApplyDamage(AttenuatedShock);
		Outcome.bDamageApplied = true;
	}
	else if (bFractured && Owner)
	{
		Owner->SetActorHiddenInGame(true);
		if (!Cast<ARuneVoxelBlock>(Owner)) ARuneVoxelBlock::SpawnFractureDebris(Owner, Owner->GetWorld());
		Outcome.bDamageApplied = true;
	}
}

void URunePhysicsComponent::ApplyHeal(float HealAmount, FRuneCastOutcome& Outcome)
{
	AActor* Owner = GetOwner();
	UHealthComponent* Health = Owner ? Owner->FindComponentByClass<UHealthComponent>() : nullptr;
	if (!Health || Health->IsDead()) return;
	const float Before = Health->GetHealth();
	Health->ApplyHeal(HealAmount);
	Outcome.bHealApplied = Health->GetHealth() > Before + KINDA_SMALL_NUMBER;
}

bool URunePhysicsComponent::ApplyKinetics(const FVector& VelocityDeltaMs, const FRuneCastContext& Context, FRuneCastOutcome& Outcome)
{
	AActor* Owner = GetOwner();
	if (!Owner) { Outcome.bUnsupportedKinetics = true; return false; }
	if (ACharacter* Character = OwnerCharacter.Get())
	{
		LastMomentumDiagnostics = FRuneMomentumDiagnostics::UnknownKinematic(VelocityDeltaMs);
		Character->LaunchCharacter(VelocityDeltaMs * RunePhysicsTuning::UECmPerMeter, false, false);
		Outcome.bImpulseApplied = true;
		return true;
	}
	UPrimitiveComponent* Prim = nullptr;
	if (UPrimitiveComponent* HitPrim = Context.HitComponent.Get())
		if (HitPrim->IsSimulatingPhysics()) Prim = HitPrim;
	if (!Prim)
	{
		Prim = Cast<UPrimitiveComponent>(Owner->GetRootComponent());
		if (Prim && !Prim->IsSimulatingPhysics()) Prim = nullptr;
	}
	if (!Prim) { Outcome.bUnsupportedKinetics = true; return false; }
	SimulatingPrimitive = Prim;
	LastMomentumDiagnostics = FRuneMomentumDiagnostics::RequestedSimulatedMass(Prim->GetMass(), VelocityDeltaMs);
	const FVector Impulse = VelocityDeltaMs * RunePhysicsTuning::UECmPerMeter;
	Prim->AddImpulse(Impulse, Context.HitBone, true);
	AccumulateMaterialImpulse(Prim->GetMass() * VelocityDeltaMs.Size());
	Outcome.bImpulseApplied = true;
	return true;
}

bool URunePhysicsComponent::ApplyGravityStatus(const FVector& GravityDeltaMs2, FRuneCastOutcome& Outcome)
{
	AActor* Owner = GetOwner();
	if (!Owner || OwnerCharacter.IsValid()) { Outcome.bUnsupportedGravity = true; return false; }
	UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Owner->GetRootComponent());
	if (!Root || !Root->IsSimulatingPhysics()) { Outcome.bUnsupportedGravity = true; return false; }
	GravityStatusDelta = GravityDeltaMs2;
	GravityTimeRemaining = RunePhysicsTuning::GravityStatusSeconds;
	LastMomentumDiagnostics = FRuneMomentumDiagnostics::Gravity(Root->GetMass(), GravityDeltaMs2, RunePhysicsTuning::FixedStepSeconds);
	SimulatingPrimitive = Root;
	ApplyGravityForce(RunePhysicsTuning::FixedStepSeconds);
	Outcome.bGravityApplied = true;
	return true;
}

void URunePhysicsComponent::ApplyGravityForce(float DeltaSeconds)
{
	UPrimitiveComponent* Prim = SimulatingPrimitive.Get();
	if (!Prim)
	{
		AActor* Owner = GetOwner();
		Prim = Owner ? Cast<UPrimitiveComponent>(Owner->GetRootComponent()) : nullptr;
		SimulatingPrimitive = Prim;
	}
	if (!Prim || !Prim->IsSimulatingPhysics()) return;
	LastMomentumDiagnostics = FRuneMomentumDiagnostics::Gravity(Prim->GetMass(), GravityStatusDelta, DeltaSeconds);
	Prim->AddImpulse(Prim->GetMass() * GravityStatusDelta * RunePhysicsTuning::UECmPerMeter * DeltaSeconds, NAME_None, false);

}

void URunePhysicsComponent::ApplyLorentzForce(float DeltaSeconds, const FVector& ExternalMagneticField)
{
	AActor* Owner = GetOwner();
	UPrimitiveComponent* Prim = Owner ? Cast<UPrimitiveComponent>(Owner->GetRootComponent()) : nullptr;
	if (!Prim || !Prim->IsSimulatingPhysics())
	{
		return;
	}
	const FVector Velocity = Prim->GetPhysicsLinearVelocity() / RunePhysicsTuning::UECmPerMeter;
	const FVector Force = ComputeLorentzForce(StoredCharge, Velocity, ExternalMagneticField);
	Prim->AddImpulse(Force * DeltaSeconds * RunePhysicsTuning::UECmPerMeter, NAME_None, false);
}

bool URunePhysicsComponent::HasPhysicalActivity() const
{
	return FMath::Abs(Temperature - AmbientTemperature) > RunePhysicsTuning::SleepTemperatureToleranceK
		|| FMath::Abs(StoredCharge) > RunePhysicsTuning::SleepChargeTolerance
		|| ResistanceTimeRemaining > 0.f || GravityTimeRemaining > 0.f
		|| StellarState.CosmicPhase != ECosmicState::None;
}

void URunePhysicsComponent::StepPassive(float DeltaSeconds)
{
	// Lightning: discharge excessive charge to the nearest conductive rune body.
	if (StoredCharge > EMTuning::LightningChargeThreshold)
	{
		AActor* Owner = GetOwner();
		URunePhysicsComponent* NearestConductor = nullptr;
		float NearestDistanceSquared = TNumericLimits<float>::Max();
		if (Owner && GetWorld())
		{
			for (TActorIterator<AActor> It(GetWorld()); It; ++It)
			{
				AActor* CandidateActor = *It;
				if (!CandidateActor || CandidateActor == Owner) continue;
				URunePhysicsComponent* Candidate = CandidateActor->FindComponentByClass<URunePhysicsComponent>();
				if (!Candidate || Candidate->Profile.GetEffectiveConductivity() <= 1.0f) continue;
				const float DistanceSquared = FVector::DistSquared(Owner->GetActorLocation(), CandidateActor->GetActorLocation());
				if (DistanceSquared < NearestDistanceSquared)
				{
					NearestDistanceSquared = DistanceSquared;
					NearestConductor = Candidate;
				}
			}
		}
		if (NearestConductor)
		{
			NearestConductor->ApplyContactChargeDelta(StoredCharge);
			NearestConductor->ApplyContactHeatDelta(EMTuning::LightningTargetHeatKelvin);
			Temperature = FMath::Clamp(Temperature + EMTuning::LightningSourceHeatKelvin,
				RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
		}
		if (Owner)
		{
			UE_LOG(LogTemp, Display, TEXT("Lightning discharge from %s"), *Owner->GetName());
		}
		StoredCharge = 0.0f;
		OnLightningDischarge.Broadcast();
	}

	if (FMath::Abs(Temperature - AmbientTemperature) > 1e-4f)
	{
		const float Alpha = 1.f - FMath::Exp(-DeltaSeconds / RunePhysicsTuning::ThermalRelaxTauSeconds);
		Temperature += (AmbientTemperature - Temperature) * Alpha;
		if (!bInContact && FMath::Abs(Temperature - AmbientTemperature) < RunePhysicsTuning::SleepSnapTolerance)
			Temperature = AmbientTemperature;
	}
	float Damage = 0.f;
	if (Temperature > RunePhysicsTuning::HeatHotThresholdK)
		Damage = (Temperature - RunePhysicsTuning::HeatHotThresholdK) * RunePhysicsTuning::HeatDamagePerKelvin;
	else if (Temperature < RunePhysicsTuning::HeatColdThresholdK)
		Damage = (RunePhysicsTuning::HeatColdThresholdK - Temperature) * RunePhysicsTuning::HeatDamagePerKelvin;
	if (Damage > KINDA_SMALL_NUMBER)
	{
		AActor* Owner = GetOwner();
		UHealthComponent* Health = Owner ? Owner->FindComponentByClass<UHealthComponent>() : nullptr;
		if (Health && !Health->IsDead()) Health->ApplyDamage(FMath::Min(Damage, RunePhysicsTuning::HeatDamageCapHPs) * DeltaSeconds);
	}
	if (ResistanceTimeRemaining > 0.f && (ResistanceTimeRemaining -= DeltaSeconds) <= 0.f)
	{
		ResistanceTimeRemaining = 0.f;
		ActiveResistance = 0.f;
	}
	if (GravityTimeRemaining > 0.f)
	{
		ApplyGravityForce(DeltaSeconds);
		if ((GravityTimeRemaining -= DeltaSeconds) <= 0.f)
		{
			GravityTimeRemaining = 0.f;
			GravityStatusDelta = FVector::ZeroVector;
		}
	}
}

float URunePhysicsComponent::GetBodyMassKg() const
{
	const UPrimitiveComponent* Prim = SimulatingPrimitive.Get();
	if (!Prim)
	{
		const AActor* Owner = GetOwner();
		Prim = Owner ? Cast<UPrimitiveComponent>(Owner->GetRootComponent()) : nullptr;
	}
	return Prim ? FMath::Max(Prim->GetMass(), 0.f) : 0.f;
}

void URunePhysicsComponent::NotifyGeboCast()
{
	++StellarState.GeboCastCount;
}

void URunePhysicsComponent::TickStellarPhysics(float DeltaSeconds)
{
	const float GravityZ = FMath::Abs(StellarField.Gravity.Z);
	float ResonancePractice = 0.f;
	if (const AActor* Owner = GetOwner())
		if (const UResonanceComponent* Resonance = Owner->FindComponentByClass<UResonanceComponent>())
			ResonancePractice = Resonance->GetPractice();
	// The stellar mass is the component's physical mass plus any captured bodies.
	// Keep the local body contribution current before evaluating phase thresholds.
	StellarState.AggregatedMassKg = FMath::Max(StellarState.AggregatedMassKg, GetBodyMassKg());
	float LightDelta = 0.f, TempDelta = 0.f, TimeDelta = 0.f, GravityMultiplier = 1.f;
	bool bSupernova = false;
	StellarState = EvaluateStellar(StellarState, GravityZ, StellarField.Temperature, StellarField.Entropy,
		ResonancePractice,
		DeltaSeconds, LightDelta, TempDelta, TimeDelta, GravityMultiplier, bSupernova);
	
	Temperature = FMath::Clamp(Temperature + TempDelta, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
	Temperature = FMath::Clamp(Temperature + TempDelta, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
	StellarField.TimeRate = FMath::Clamp(StellarField.TimeRate + TimeDelta, 0.05f, 2.f);
	StellarField.Temperature = FMath::Clamp(StellarField.Temperature + TempDelta, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
	StellarField.LightFlux = FMath::Max(0.f, StellarField.LightFlux + LightDelta * DeltaSeconds);
	StellarField.Temperature = FMath::Clamp(StellarField.Temperature + TempDelta, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
	StellarField.LightFlux = FMath::Max(0.f, StellarField.LightFlux + LightDelta * DeltaSeconds);
	if (GravityMultiplier > 1.f)
		StellarField.Gravity.Z = -9.81f * GravityMultiplier;
	switch (StellarState.CosmicPhase)
	{
	case ECosmicState::Protostar: StellarField.Void = FMath::Clamp(StellarField.Void + .5f * DeltaSeconds, 0.f, 10.f); break;
	case ECosmicState::Star: StellarField.Void = FMath::Clamp(StellarField.Void + DeltaSeconds, 0.f, 10.f); break;
	case ECosmicState::BlackHole: StellarField.Void = 10.f; break;
	default: break;
	}
	if (StellarField.Void >= 8.f && StellarState.CosmicPhase == ECosmicState::Star)
		StellarField.Entropy = FMath::Clamp(StellarField.Entropy + .1f * DeltaSeconds, 0.f, 1.f);
	if (AActor* Owner = GetOwner())
		if (StellarState.CosmicPhase == ECosmicState::BlackHole)
			Owner->CustomTimeDilation = StellarField.TimeRate;
	if (bSupernova) OnSupernovaTriggered.Broadcast();
}

void URunePhysicsComponent::TickFixedStep(float DeltaSeconds, URunePhysicsWorldSubsystem* Coordinator)
{
	LastStepSeconds = DeltaSeconds;
	const float MaterialImpulseNs = PendingMaterialImpulseNs;
	PendingMaterialImpulseNs = 0.f;
	if (ApplyMaterialImpulse(MaterialProfile, MaterialImpulseNs))
	{
		OnFracturePressure.Broadcast();
	}
	if (bAsleep && !HasPhysicalActivity()
		&& StellarState.GeboCastCount == 0
		&& StellarState.CosmicPhase == ECosmicState::None)
		return;
	ApplyLorentzForce(DeltaSeconds, StellarField.MagneticField);
	StepPassive(DeltaSeconds);
	TickStellarPhysics(DeltaSeconds);
	if (!HasPhysicalActivity()) bAsleep = true;
}

void URunePhysicsComponent::ApplyContactHeatDelta(float DeltaKelvin)
{
	if (!FMath::IsFinite(DeltaKelvin) || FMath::Abs(DeltaKelvin) < 1e-8f) return;
	Temperature = FMath::Clamp(Temperature + DeltaKelvin, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
	bAsleep = false;
}

void URunePhysicsComponent::ApplyContactChargeDelta(float DeltaCharge)
{
	if (!FMath::IsFinite(DeltaCharge) || FMath::Abs(DeltaCharge) < 1e-8f) return;
	StoredCharge = FMath::Clamp(StoredCharge + DeltaCharge,
		-RunePhysicsTuning::ChargeMax, RunePhysicsTuning::ChargeMax);
	bAsleep = false;
}

void URunePhysicsComponent::AccumulateMaterialImpulse(float ImpulseNs)
{
	if (FMath::IsFinite(ImpulseNs) && ImpulseNs > 0.f)
	{
		PendingMaterialImpulseNs += ImpulseNs;
	}
}

bool URunePhysicsComponent::ApplyMaterialImpulse(FMaterialProfile& Material, float ImpulseNs)
{
	if (!FMath::IsFinite(ImpulseNs) || ImpulseNs <= ChemTuning::StrongImpulseThresholdNs)
	{
		return false;
	}
	if (Material.Plasticity > ChemTuning::DuctilePlasticityThreshold)
	{
		Material.PlasticDeformation += (ImpulseNs - ChemTuning::StrongImpulseThresholdNs)
			* Material.Plasticity * ChemTuning::PlasticDeformationPerNs;
	}
	return Material.Plasticity < ChemTuning::BrittlePlasticityThreshold;
}

void URunePhysicsComponent::HandleMaterialLightning()
{
	if (MaterialProfile.bIsMagnetic || MaterialProfile.ElectricalConductivity > 0.f)
	{
		MaterialProfile.MagnetizationLevel += ChemTuning::LightningMagnetizationStep;
	}
}
