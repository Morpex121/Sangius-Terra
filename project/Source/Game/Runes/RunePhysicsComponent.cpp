#include "RunePhysicsComponent.h"
#include "WMS/WmsCopperBridge.h"
#include "SliceRouter.h"
#include "World/TerraWorldFrame.h"
#include "World/ZoneSaveGame.h"
#include "RuneEffectSolver.h"
#include "Casting/CastRequest.h"
#include "RuneVoxelBlock.h"
#include "../Materials/FractureGC.h"
#include "RuneFieldChaos.h"
#include "RunePhysicsWorldSubsystem.h"
#include "RuneChargeMaterial.h"
#include "ResonanceComponent.h"
#include "HealthComponent.h"
#include "../Materials/MaterialStateComponent.h"
#include "GravityWellActor.h"
#include "RuneActiveBodyBudget.h"
#include "RuneWindSubsystem.h"
#include "World/WorldRulesData.h"
#include "World/GameTimeSubsystem.h"
#include "Engine/GameInstance.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GeometryCollection/GeometryCollectionComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "../Physics/EMTuning.h"
#include "Physics/EMNetworkSubsystem.h"
#include "../Physics/ChemTuning.h"
#include "../Physics/PhysicalUnits.h"
#include "Physics/Experimental/PhysScene_Chaos.h"

namespace
{
	// Stellar controller re-Start horizon, seconds. Phased stellar gravity persists
	// across ticks; the controller generation is renewed from the live phase state
	// when the horizon (or the amplification change) closes it. Blob-unique name.
	constexpr float RunePhysicsCompStellarHorizonSeconds = 30.0f;

	// Feature 24 impact fracture: bounded fracture window so a mass pile-up cannot
	// cascade hundreds of breaks in one frame. Keyed on WORLD time (not GFrameCounter,
	// which fixture pumps never advance). Blob-unique RuneImpact* names.
	constexpr float RuneImpactBudgetWindowS = 1.f / 30.f;
	constexpr int32 RuneImpactMaxFracturesPerWindow = 8;
	TWeakObjectPtr<UWorld> RuneImpactBudgetWorld;
	float RuneImpactBudgetTimeS = -1.f;
	int32 RuneImpactBudgetCount = 0;
}

URunePhysicsComponent::URunePhysicsComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	LightningMaterialHandle = OnLightningDischarge.AddUObject(this, &URunePhysicsComponent::HandleMaterialLightning);
}

URunePhysicsComponent::~URunePhysicsComponent() = default;

FVector URunePhysicsComponent::ComputeLorentzForce(float Charge, const FVector& Velocity, const FVector& MagneticField)
{
	return Charge * FVector::CrossProduct(Velocity, MagneticField);
}

void URunePhysicsComponent::BeginPlay()
{
	Super::BeginPlay();
	bUsesWorldThermal=FTerraWorldFrame::Get(GetWorld())!=nullptr;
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
	// Controllers hold scene references: release while the physics scene is alive.
	ReleaseFieldControllers();
	OnLightningDischarge.Remove(LightningMaterialHandle);
	if (UWorld* World = GetWorld())
	{
		if (URunePhysicsWorldSubsystem* Coordinator = World->GetSubsystem<URunePhysicsWorldSubsystem>())
			Coordinator->UnregisterComponent(this);
	}
	ReleaseImpactHook();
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

void URunePhysicsComponent::InheritThermalState(const URunePhysicsComponent* Source)
{
	if (!Source)
	{
		return;
	}
	// Live-state copy, not a re-derivation from the material enum: the target's
	// accumulated temperature/charge and its tuned profile must survive fracture.
	Profile = Source->Profile;
	MaterialProfile = Source->MaterialProfile;
	Temperature = Source->Temperature;
	StoredCharge = Source->StoredCharge;
}

bool URunePhysicsComponent::ApplyCastBool(const TArray<FRune>& Chain, const FRuneCastContext& Context)
{
	return ApplyCast(Chain, Context).AnyEffect();
}

FRuneCastOutcome URunePhysicsComponent::ApplyCast(const TArray<FRune>& Chain, const FRuneCastContext& Context)
{
	FRuneCastOutcome Outcome;
	const auto* SharedFrame=FTerraWorldFrame::Get(GetWorld());
	FWmsWriteScope WmsAdmission(GetOwner());
	if (!WmsAdmission.Allowed() || (SharedFrame && (!SharedFrame->CanSimulate() ||
		!IsValid(GetOwner()) || GetOwner()->IsHidden())))
	{
		Outcome.bRejected = true;
		return Outcome;
	}
	if (AActor* Owner = GetOwner())
		if (Owner->HasNetOwner() && !Owner->HasAuthority()) return Outcome;
	// LOG-47: a cast target is importance-woken to FULL sim immediately,
	// regardless of distance (decays after SimLodImportanceWindowSeconds).
	MarkCastTarget();
	FRuneEffectPackage Package;
	if (SharedFrame)
	{
		// One request per hit. Payment stays with the caster, including piercing casts.
		FRuneChain Runes;
		Runes.Runes = Chain;
		const FCastRequest Request(Context.CasterActor.Get(), ETargetMode::ACTOR, Runes,
			0.f, Context.HitPosition, GetOwner());
		Package = URuneEffectSolver::ResolvePackage(Request.GetRuneChain().Runes,
			Profile.ToEnvironmentState(), Context.CastDirection, ActiveResistance, &Request);
	}
	else
	{
		Package = URuneEffectSolver::BuildEffectPackage(
			Chain, Profile.ToEnvironmentState(), Context.CastDirection, ActiveResistance);
	}
	if (!Package.bValid)
	{
		Outcome.bRejected = true;
		return Outcome;
	}
	int32 GeboRunes = 0;
	for (const FRune& Rune : Chain)
		if (Rune.Id == ERuneId::Gebo) ++GeboRunes;
	if (GeboRunes > 0)
	{
		// H2: Гебо×5 ритуал = chainLength×3 кастов; обычный каст — по руне.
		if (Context.CastSpeed == static_cast<uint8>(ECastSpeed::Ritual)) NotifyGeboRitual(Chain.Num());
		else for (int32 Gi = 0; Gi < GeboRunes; ++Gi) NotifyGeboCast();
	}
	// LOG-44 F3: high runes seed cosmic phases directly; TickStellarPhysics manifests them.
	for (const FRune& CosmicRune : Chain)
	{
		if (CosmicRune.Id == ERuneId::TheOne || CosmicRune.Id == ERuneId::Chaos || CosmicRune.Id == ERuneId::Cosmos)
		{
			TriggerCosmicFromRune(CosmicRune.Id);
		}
	}
	Temperature=GetTemperature();
	LastCastEnergyDiagnostics.Begin(Temperature, StoredCharge, Package.TemperatureDelta, Package.ChargeDelta);
	const float ObservedT0 = Temperature;
	const float ObservedQ0 = StoredCharge;
	const UHealthComponent* Health = GetOwner()->FindComponentByClass<UHealthComponent>();
	const bool Shock=Package.bFractured || Package.bHasThermalShock;
	// Publish a procedural replacement only after this cast has written all
	// extensive quantities. Damage on living targets keeps its original order.
	const bool DeferShock=Shock && SharedFrame && !Health && SliceRouter::IsProcedural(GetOwner());
	if (Shock && !DeferShock) ApplyThermalShock(Package.ThermalShock, Outcome, &Context);
	if (!(Health && Health->IsDead()))
	{
		if (Package.bHasHeal) ApplyHeal(Package.HealAmount, Outcome);
		if (Package.bHasKinetics) ApplyKinetics(Package.VelocityDelta, Context, Outcome);
		if (Package.bHasHeat)
		{
			// Cast heat goes through the enthalpy model AND the source ledger — never
			// a direct Temperature mutation: gameplay T must equal the SI enthalpy T
			// and the injection ledger must record the cast joules (no double count).
			const FName CastHeatSource(TEXT("Cast"));
			UMaterialStateComponent* HeatState=nullptr;
			FMaterialProfile* HeatProfile = &MaterialProfile;
			float HeatMassKg = 0.f;
			if (AActor* HeatOwner = GetOwner())
			{
				if (UMaterialStateComponent* Material = HeatOwner->FindComponentByClass<UMaterialStateComponent>())
				{
					HeatState=Material;
					HeatProfile = &Material->Profile;
					HeatMassKg = Material->GetMassKg();
				}
			}
			if (HeatMassKg <= 0.f) { HeatMassKg = GetBodyMassKg(); }
			if (HeatMassKg <= 0.f)
			{
				// Static geometry has no physics mass: derive from bounds * density
				// (same derivation as UMaterialStateComponent::GetMassKg).
				if (const AActor* MassOwner = GetOwner())
				{
					if (const UPrimitiveComponent* MassPrim = MassOwner->FindComponentByClass<UPrimitiveComponent>())
					{
						const FVector Ext = MassPrim->Bounds.BoxExtent * 2.f;
						HeatMassKg = Ext.X * Ext.Y * Ext.Z * 1e-6f * FMath::Max(HeatProfile->Density_kgm3, 0.f);
					}
				}
			}
			if (HeatMassKg <= 0.f) { HeatMassKg = 1.f; }
			const float H0 = HeatProfile->EnthalpyJPerKgAtTemperature(HeatProfile->Temperature_K);
			const float H1 = HeatProfile->EnthalpyJPerKgAtTemperature(FMath::Max(0.f, HeatProfile->Temperature_K + Package.TemperatureDelta));
			const double RequestJ=double(HeatMassKg)*(double(H1)-H0);
			float AddedJ=0.f;
			if(SharedFrame && HeatState && HeatState->GetMassKg()>0.f)
			{
				if(HeatState->CanExchangeHeat(RequestJ) && FMath::Abs(RequestJ)<=MAX_flt)
				{
					HeatState->ExchangeHeatJ(RequestJ);
					AddedJ=static_cast<float>(RequestJ);
				}
			}
			else AddedJ=HeatProfile->AddHeatEnergy(HeatMassKg * (H1 - H0), HeatMassKg);
			Temperature = FMath::Clamp(HeatProfile->Temperature_K, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
			if(!SharedFrame || AddedJ!=0.f) MagicInjectionJBySource.FindOrAdd(CastHeatSource) += AddedJ;
            if (FParse::Param(FCommandLine::Get(),TEXT("TerraTrace")) && GetOwner() && GetWorld())
            {
                UE_LOG(LogTemp, Display, TEXT("R3_CAUSE kind=Cast frame=%llu time=%.6f src=Rune dst=%s kg=%.9g K=%.9g J=%.9g H=%.9g"),
                    uint64(GFrameCounter),GetWorld()->GetTimeSeconds(),*GetOwner()->GetName(),HeatMassKg,HeatProfile->Temperature_K,AddedJ,HeatProfile->InternalEnergy_J);
            }
			if(!SharedFrame || AddedJ!=0.f) Outcome.bStateChangeApplied = true;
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
		// LOG-44 F2: Death/Space/Chaos schools manifest as cast outcomes.
		if (Package.bHasDeath)
		{
			ApplyDeath(Package.DeathDamage, Outcome);
			// LOG-44 F4: Blood school — lifesteal heals the caster from necrosis damage.
			if (Outcome.bDeathApplied && Context.CasterActor.IsValid())
			{
				if (UHealthComponent* CasterHealth = Context.CasterActor->FindComponentByClass<UHealthComponent>())
				{
					if (!CasterHealth->IsDead())
					{
						CasterHealth->ApplyHeal(Package.DeathDamage * RunePhysicsTuning::BloodLifestealFraction);
						Outcome.bBloodApplied = true;
					}
				}
			}
		}
		if (Package.bHasSpace) ApplySpace(Package.SpaceBlinkDistanceCm, Context, Outcome);
		if (Package.bHasChaos) ApplyChaos(Package.ChaosIntensity, Context, Outcome);
		// LOG-44 F4: Time/Memory/Nature schools manifest as cast outcomes.
		if (Package.bHasTime) ApplyTime(Package.TimeRateDelta, Outcome);
		if (Package.bHasMemory) ApplyMemory(Package.MemoryDelta, Outcome);
		if (Package.bHasNature) ApplyNature(Outcome);
	}
	if(DeferShock && IsValid(GetOwner()) && !GetOwner()->IsHidden())
		ApplyThermalShock(Package.ThermalShock, Outcome, &Context);
	LastCastEnergyDiagnostics.Complete(Temperature, StoredCharge);
	if (HasPhysicalActivity()) bAsleep = false;
	FRuneCastObservation Observed;
	Observed.Chain = Chain;
	Observed.Caster = Context.CasterActor;
	Observed.Target = GetOwner();
	Observed.TargetEnvironment = Profile.ToEnvironmentState();
	Observed.PredictedTemperatureDelta = Package.TemperatureDelta;
	Observed.ActualTemperatureDelta = Temperature - ObservedT0;
	Observed.PredictedChargeDelta = Package.ChargeDelta;
	Observed.ActualChargeDelta = StoredCharge - ObservedQ0;
	Observed.Speed = Context.CastSpeed;
	if (Outcome.bStateChangeApplied || Outcome.bDamageApplied) WmsCopperNotifyActor(GetOwner());
	OnRuneCastObserved.Broadcast(Observed);
	return Outcome;
}

void URunePhysicsComponent::ApplyThermalShock(float AttenuatedShock, FRuneCastOutcome& Outcome, const FRuneCastContext* Context)
{
	AActor* Owner = GetOwner();
	UHealthComponent* Health = Owner ? Owner->FindComponentByClass<UHealthComponent>() : nullptr;
	const bool bFractured = AttenuatedShock > Profile.FractureThreshold + KINDA_SMALL_NUMBER;
	if (Health)
	{
		Health->ApplyDamage(AttenuatedShock);
		Outcome.bDamageApplied = true;
	}
	else if (bFractured && SliceRouter::IsProcedural(Owner))
	{
		Outcome.bDamageApplied = SliceRouter::TryImpact(Owner, Context ? Context->CastDirection : FVector::ForwardVector);
	}
	else if (bFractured && Owner)
	{
		Owner->SetActorHiddenInGame(true);
		if (!Cast<ARuneVoxelBlock>(Owner))
		{
			// Owner playtest BUG 1 ("штуки не распадаются на части себя"): the
			// fractured object must break into parts of ITSELF. GC variant 2 is
			// the primary production path — FractureGCRuntimeCut extracts the
			// target's actual mesh + material, cuts along the aim, and the
			// fragment inherits live T/Phase/Charge. Voxel debris (source-mesh
			// cells) stays the fallback when the mesh refuses the runtime cut
			// (no CPU-readable LOD0, degenerate geometry). Voxel blocks scatter
			// themselves (UpdateVoxelReaction) and are skipped entirely.
			const FVector GcHitPoint = (Context && !Context->HitPosition.IsNearlyZero())
				? Context->HitPosition : Owner->GetActorLocation();
			const FVector GcAim = Context ? Context->CastDirection : FVector::ForwardVector;
			FractureGC::FRuneGcCutResult GcCut;
			const int32 GcSpawned = FractureGC::FractureGCProductionFracture(Owner, GcHitPoint, GcAim, 4, &GcCut);
			if (GcSpawned <= 0)
			{
				ARuneVoxelBlock::SpawnFractureDebris(Owner, Owner->GetWorld());
			}
		}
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

void URunePhysicsComponent::ApplyDeath(float Damage, FRuneCastOutcome& Outcome)
{
	AActor* Owner = GetOwner();
	UHealthComponent* Health = Owner ? Owner->FindComponentByClass<UHealthComponent>() : nullptr;
	if (!Health || Health->IsDead() || Damage <= KINDA_SMALL_NUMBER) return;
	Health->ApplyDamage(Damage);
	Outcome.bDeathApplied = true;
}

void URunePhysicsComponent::ApplySpace(float DistanceCm, const FRuneCastContext& Context, FRuneCastOutcome& Outcome)
{
	AActor* Owner = GetOwner();
	if (!Owner || DistanceCm <= KINDA_SMALL_NUMBER) return;
	FVector Dir = Context.CastDirection.GetSafeNormal();
	if (Dir.IsNearlyZero()) Dir = FVector::ForwardVector;
	// Sweep teleport: works for props and characters without a physics launch.
	Owner->SetActorLocation(Owner->GetActorLocation() + Dir * DistanceCm, true);
	Outcome.bSpaceApplied = true;
}

void URunePhysicsComponent::ApplyChaos(float Intensity, const FRuneCastContext& Context, FRuneCastOutcome& Outcome)
{
	AActor* Owner = GetOwner();
	if (!Owner) return;
	const float Speed = FMath::Min(Intensity * RunePhysicsTuning::ChaosImpulsePerEntropy,
		RunePhysicsTuning::MaxVelocityDeltaMs);
	const FVector VelMs = FMath::VRand() * Speed;
	if (ACharacter* Character = OwnerCharacter.Get())
	{
		Character->LaunchCharacter(VelMs * RunePhysicsTuning::UECmPerMeter, false, false);
	}
	else if (UPrimitiveComponent* Prim = ResolveSimulatingPrimitive())
	{
		Prim->AddImpulse(VelMs * RunePhysicsTuning::UECmPerMeter, NAME_None, true);
	}
	UHealthComponent* Health = Owner->FindComponentByClass<UHealthComponent>();
	if (Health && !Health->IsDead())
	{
		Health->ApplyDamage(Intensity * RunePhysicsTuning::ChaosDamagePerEntropy);
	}
	Outcome.bChaosApplied = true;
}

bool URunePhysicsComponent::RestoreStoredCharge(float Value)
{
    if (!FMath::IsFinite(Value) || FMath::Abs(Value)>RunePhysicsTuning::ChargeMax) return false;
    StoredCharge=Value;
    if (Value!=0.f) bAsleep=false;
    return true;
}

bool URunePhysicsComponent::RestoreClockRates(float ProcessRate,float ActorRate)
{
    AActor* Owner=GetOwner();
    if(!IsValid(Owner) || !ValidClockRates(ProcessRate,ActorRate)) return false;
    StellarField.TimeRate=ProcessRate;
    Owner->CustomTimeDilation=ActorRate;
    return true;
}

void URunePhysicsComponent::ApplyTime(float TimeRateDelta, FRuneCastOutcome& Outcome)
{
	if (AActor* Owner = GetOwner())
	{
		if(!FMath::IsFinite(TimeRateDelta)) return;
        const float Rate=RunePhysicsTuning::TimeRateClamp(1.f+TimeRateDelta);
        if(!RestoreClockRates(Rate,Rate)) return;
		Outcome.bTimeApplied = true;
	}
}

void URunePhysicsComponent::ApplyMemory(float MemoryDelta, FRuneCastOutcome& Outcome)
{
	EchoTemperatureK = Temperature;
	MemoryEchoLevel += MemoryDelta;
	Outcome.bMemoryApplied = true;
}

void URunePhysicsComponent::ApplyNature(FRuneCastOutcome& Outcome)
{
	RegenTimeRemaining = RunePhysicsTuning::NatureRegenDurationSeconds;
	RegenPerSecond = RunePhysicsTuning::NatureRegenPerSecond;
	Outcome.bNatureApplied = true;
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
	UWorld* World = GetWorld();
	FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
	if (!Scene) { Outcome.bUnsupportedGravity = true; return false; }
	if (!GravityController) GravityController = new RuneFieldChaos::FController(*Scene);
	// Uniform conservative field phi=-a*r; the acceleration is the granted delta
	// itself and the center is the body at cast. Distance-independent, so the body
	// stays admitted for the whole status lifetime once accepted.
	RuneFieldSI::FProfile FieldProfile;
	FieldProfile.bUniform = true;
	FieldProfile.UniformAccelerationMPerS2 = { GravityDeltaMs2.X, GravityDeltaMs2.Y, GravityDeltaMs2.Z };
	FieldProfile.WindowStartM = 1.0;
	FieldProfile.CutoffM = 10000.0;
	const FVector CenterCm = Root->GetComponentLocation();
	TArray<UPrimitiveComponent*> Candidates;
	Candidates.Add(Root);
	FString Error;
	if (!GravityController->Start(FieldProfile, CenterCm, RunePhysicsTuning::GravityStatusSeconds, Candidates, Error))
	{
		Outcome.bUnsupportedGravity = true;
		return false;
	}
	GravityStatusDelta = GravityDeltaMs2;
	GravityTimeRemaining = RunePhysicsTuning::GravityStatusSeconds;
	LastMomentumDiagnostics = FRuneMomentumDiagnostics::Gravity(Root->GetMass(), GravityDeltaMs2, RunePhysicsTuning::FixedStepSeconds);
	SimulatingPrimitive = Root;
	Outcome.bGravityApplied = true;
	return true;
}

void URunePhysicsComponent::PollGravityField()
{
	if (!GravityController) return;
	RuneFieldChaos::FOutput Out;
	while (GravityController->Pop(Out))
	{
		if (!Out.bLedgerValid) continue;
		LastFieldLedger = Out.Ledger;
		if (Out.bTerminal) ++FieldTerminalReceipts;
		if (Out.bValid)
		{
			const auto& J = Out.Step.SupportImpulseKgMPerS;
			FieldReactionImpulseKgMs += FVector(J.X, J.Y, J.Z);
		}
	}
}

void URunePhysicsComponent::PollStellarField()
{
	if (!StellarController) return;
	RuneFieldChaos::FOutput Out;
	while (StellarController->Pop(Out))
	{
		// A closed horizon while the phase still demands force re-arms the next Start.
		if (Out.bTerminal) bStellarFieldActive = false;
	}
}

UPrimitiveComponent* URunePhysicsComponent::ResolveSimulatingPrimitive() const
{
	if (UPrimitiveComponent* Prim = SimulatingPrimitive.Get())
	{
		if (Prim->IsSimulatingPhysics()) return Prim;
	}
	const AActor* Owner = GetOwner();
	if (!Owner) return nullptr;
	UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Owner->GetRootComponent());
	if (Root) return Root->IsSimulatingPhysics() ? Root : nullptr;
	// GC fragment carriers root a plain USceneComponent; the simulating body is
	// a child GeometryCollection component. Without this fallback the impact
	// hook never binds on debris and a hard landing never breaks it (RED PIE).
	TArray<UPrimitiveComponent*> Prims;
	Owner->GetComponents<UPrimitiveComponent>(Prims);
	for (UPrimitiveComponent* P : Prims)
	{
		if (P && P->IsSimulatingPhysics()) return P;
	}
	return nullptr;
}

void URunePhysicsComponent::ReleaseFieldControllers()
{
	// Controller destruction touches the physics scene: the scene must still be alive.
	if (GravityController) { GravityController->Cancel(); delete GravityController; GravityController = nullptr; }
	if (StellarController) { StellarController->Cancel(); delete StellarController; StellarController = nullptr; }
	bStellarFieldActive = false;
	StellarAppliedAcceleration = FVector::ZeroVector;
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
	if(StoredCharge==0.f || Velocity.IsZero() || Owner->IsHidden()) return;
    FVector Field=ExternalMagneticField;
    if(const auto* Network=Owner->GetWorld()->GetSubsystem<UEMNetworkSubsystem>())
        Field+=Network->SampleMagneticTesla(Prim->GetCenterOfMass(),Owner);
    const double Mass=Prim->GetMass();
    const double Dt=double(DeltaSeconds)*RunePhysicsTuning::TimeRateClamp(StellarField.TimeRate);
    if(!(Mass>0. && Dt>0.) || Field.ContainsNaN() || Field.IsZero()) return;
    // Boris magnetic rotation. Unlike a forward kick this does no work.
    const FVector Half=Field*(.5*Dt*StoredCharge/Mass);
    const FVector Mid=Velocity+FVector::CrossProduct(Velocity,Half);
    const FVector DeltaV=FVector::CrossProduct(Mid,Half)*(2./(1.+Half.SizeSquared()));
    if(!DeltaV.IsZero() && !DeltaV.ContainsNaN())
        Prim->AddImpulse(DeltaV*(Mass*RunePhysicsTuning::UECmPerMeter),NAME_None,false);
}

bool URunePhysicsComponent::HasPhysicalActivity() const
{
	return FMath::Abs(Temperature - AmbientTemperature) > RunePhysicsTuning::SleepTemperatureToleranceK
		|| FMath::Abs(StoredCharge) > RunePhysicsTuning::SleepChargeTolerance
		|| ResistanceTimeRemaining > 0.f || GravityTimeRemaining > 0.f || RegenTimeRemaining > 0.f
		|| StellarState.CosmicPhase != ECosmicState::None;
}

void URunePhysicsComponent::StepPassive(float DeltaSeconds)
{
	// Contact sinks take precedence over a free arc, even before the
	// broadphase's next refresh. An open circuit retains passive decay.
	if (FMath::Abs(StoredCharge) > EMTuning::LightningChargeThreshold && StellarField.TimeRate > 0.f
		&& GetOwner() && !GetOwner()->IsHidden() && GetWorld())
	{
		auto* Owner = GetOwner();
		const auto* Root = Cast<UPrimitiveComponent>(Owner->GetRootComponent());
		URunePhysicsComponent* Nearest = nullptr;
		double Best = TNumericLimits<double>::Max();
		bool bContact = false;
		auto Consider = [&](URunePhysicsComponent* Candidate)
		{
			if (!Candidate || Candidate == this) return;
			AActor* Other = Candidate->GetOwner();
			if (!Other || Other == Owner || Other->IsHidden()) return;
			const float K = RuneChargeMaterial::Conductivity(Candidate);
			if (!(K > 0.f)) return;
			const auto* Prim = Cast<UPrimitiveComponent>(Other->GetRootComponent());
			if (Root && Prim && FVector::DistSquared(Root->Bounds.Origin,Prim->Bounds.Origin) <=
				FMath::Square(Root->Bounds.SphereRadius + Prim->Bounds.SphereRadius + RunePhysicsTuning::ContactProximityCm))
			{
				bContact = true;
				return;
			}
			if (K <= 1.f || Candidate->GetStellarField().TimeRate <= 0.f) return;
			const double D = FVector::DistSquared(Owner->GetActorLocation(), Other->GetActorLocation());
			if (D < Best) { Best = D; Nearest = Candidate; }
		};
		auto* Coordinator = GetWorld()->GetSubsystem<URunePhysicsWorldSubsystem>();
		if (Coordinator && Coordinator->GetRegisteredComponentCount() > 0)
		{
			for (const auto& Entry : Coordinator->GetRegisteredComponents())
			{
				Consider(Entry.Get());
				if (bContact) break;
			}
		}
		else
		{
			// Pre-BeginPlay worlds have not registered their components yet.
			for (TActorIterator<AActor> It(GetWorld()); It && !bContact; ++It)
				Consider(It->FindComponentByClass<URunePhysicsComponent>());
		}
		if (Nearest && !bContact)
		{
			StoredCharge = 0.f;
			WmsCopperNotifyActor(GetOwner());
			RuneChargeMaterial::ArcHeat(Nearest, EMTuning::LightningTargetHeatKelvin);
			RuneChargeMaterial::ArcHeat(this, EMTuning::LightningSourceHeatKelvin);
			UE_LOG(LogTemp, Display, TEXT("Lightning discharge from %s to %s"), *Owner->GetName(), *Nearest->GetOwner()->GetName());
			OnLightningDischarge.Broadcast();
		}
	}

	if(const auto* State=SharedThermalBody())
        Temperature=State->Profile.Temperature_K;
    else if (FMath::Abs(Temperature - AmbientTemperature) > 1e-4f)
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
	// LOG-44 F4: Nature regen status heals the owner while it runs.
	if (RegenTimeRemaining > 0.f)
	{
		AActor* Owner = GetOwner();
		UHealthComponent* Health = Owner ? Owner->FindComponentByClass<UHealthComponent>() : nullptr;
		if (Health && !Health->IsDead()) Health->ApplyHeal(RegenPerSecond * DeltaSeconds);
		RegenTimeRemaining = FMath::Max(0.f, RegenTimeRemaining - DeltaSeconds);
	}
	if (GravityTimeRemaining > 0.f)
	{
		// Drain controller receipts (ledger/terminal) while the status runs; the
		// controller itself is the only force path for the status.
		PollGravityField();
		if ((GravityTimeRemaining -= DeltaSeconds) <= 0.f)
		{
			GravityTimeRemaining = 0.f;
			GravityStatusDelta = FVector::ZeroVector;
			if (GravityController) GravityController->Cancel();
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
	// GetMass() logs a warning on every call for non-simulating bodies. Static
	// geometry (beams, parkour cubes, fracture debris) carries RunePhysics for cast
	// heat but has no physics mass; calling GetMass on it each tick spams warnings
	// and tanks the frame rate (owner playtest LOG-44). Guard it.
	if (!Prim || !Prim->IsSimulatingPhysics())
	{
		return 0.f;
	}
	return FMath::Max(Prim->GetMass(), 0.f);
}

void URunePhysicsComponent::NotifyGeboCast()
{
	++StellarState.GeboCastCount;
}

void URunePhysicsComponent::NotifyGeboRitual(int32 ChainLength)
{
	// H2: явный ритуал Гебо×N = chainLength×3 кастов (предрешено владельцем).
	StellarState.GeboCastCount += ChainLength * 3;
}

// LOG-44 F3: high-rune fast-path into the existing stellar state. The values
// sustain the phase under EvaluateStellar (amp>100 Star, amp>500 BlackHole);
// physical manifestation stays on the unchanged TickStellarPhysics path.
void URunePhysicsComponent::TriggerCosmicFromRune(ERuneId Id)
{
	switch (Id)
	{
	case ERuneId::TheOne:
		StellarState.GeboCastCount = FMath::Max(StellarState.GeboCastCount, 200);
		StellarState.AggregatedMassKg = FMath::Max(StellarState.AggregatedMassKg, 200.f);
		StellarState.StellarPressure = 1.f;
		StellarState.CosmicPhase = ECosmicState::Star;
		StellarField.Temperature = FMath::Max(StellarField.Temperature, StellarThresholds::Star_Temp);
		bAsleep = false;
		break;
	case ERuneId::Chaos:
		StellarState.GeboCastCount = FMath::Max(StellarState.GeboCastCount, 200);
		StellarState.AggregatedMassKg = FMath::Max(StellarState.AggregatedMassKg, 200.f);
		StellarState.CosmicPhase = ECosmicState::Supernova;
		StellarState.PhaseTickCount = 0;
		bAsleep = false;
		OnSupernovaTriggered.Broadcast();
		break;
	case ERuneId::Cosmos:
		StellarState.GeboCastCount = FMath::Max(StellarState.GeboCastCount, 2000);
		StellarState.AggregatedMassKg = FMath::Max(StellarState.AggregatedMassKg, 600.f);
		StellarState.CosmicPhase = ECosmicState::BlackHole;
		StellarField.Temperature = FMath::Max(StellarField.Temperature, StellarThresholds::Star_Temp);
		bAsleep = false;
		break;
	default: break;
	}
}

void URunePhysicsComponent::TickStellarPhysics(float DeltaSeconds)
{
	FWmsWriteScope WmsAdmission(GetOwner());
	if (!WmsAdmission.Allowed()) return;
	// Base gravity input only: the amplified StellarField.Gravity output is NEVER
	// read back here. The old read-back fed the phase multiplier into its own
	// input (self-feedback). StellarGravityZ defaults to -9.81, matching the
	// FFieldState default, so un-fed production behavior is unchanged.
	const float GravityZ = FMath::Abs(StellarGravityZ);
	float ResonancePractice = 0.f;
	if (const AActor* Owner = GetOwner())
		if (const UResonanceComponent* Resonance = Owner->FindComponentByClass<UResonanceComponent>())
			ResonancePractice = Resonance->GetPractice();
	// The stellar mass is the component's physical mass plus any captured bodies.
	// Keep the local body contribution current before evaluating phase thresholds.
	StellarState.AggregatedMassKg = FMath::Max(StellarState.AggregatedMassKg, GetBodyMassKg());
	PollStellarField();
	float LightDelta = 0.f, TempDelta = 0.f, TimeDelta = 0.f, GravityMultiplier = 1.f;
	const ECosmicState PreviousCosmicPhase = StellarState.CosmicPhase;
	bool bSupernova = false;
	StellarState = EvaluateStellar(StellarState, GravityZ, StellarField.Temperature, StellarField.Entropy,
		ResonancePractice,
		DeltaSeconds, LightDelta, TempDelta, TimeDelta, GravityMultiplier, bSupernova);

	// H1 (LOG-26): PHYSICAL Schwarzschild radius r_s = 2*G*M/c^2 (SI) alongside the
	// game capture horizon (StellarState.SchwarzschildRadiusM = MagicHorizonM). The
	// HUD reads both via GetPhysicalSchwarzschildRadiusM/GetMagicHorizonM; capture
	// in StepBlackHoles keeps using the game horizon only (gameplay unchanged).
	PhysicalSchwarzschildRadiusM = static_cast<float>(2.0 * PhysicalUnits::GravitationalConstant
		* StellarState.AggregatedMassKg / (PhysicalUnits::SpeedOfLight * PhysicalUnits::SpeedOfLight));

	// Each delta is applied exactly once per tick (the duplicated temperature and
	// light-flux lines that double-added them every tick are removed).
	// H1 (LOG-26/LOG-21): supernova heat is a MAGIC injection — the requested kelvin
	// delta is converted to joules and routed through the enthalpy ledger
	// (FMaterialProfile::AddHeatEnergy) with the source tag "Supernova"; the body
	// temperature then follows the enthalpy model, never a direct +50000 K mutation.
	const bool bSupernovaHeat = bSupernova || StellarState.CosmicPhase == ECosmicState::Supernova
		|| PreviousCosmicPhase == ECosmicState::Supernova;
	UMaterialStateComponent* Material = nullptr;
	if (TempDelta > 0.f && GetOwner())
	{
		Material = GetOwner()->FindComponentByClass<UMaterialStateComponent>();
	}
	if (Material && (bSupernovaHeat || StellarState.CosmicPhase == ECosmicState::Star))
	{
		// Stellar output is volumetric. Resolve latent heat through the same
		// profile as casting; never count initialization as injected energy.
		FMaterialProfile& Bulk = Material->Profile;
		const float MassKg = Material->GetMassKg();
		const float BeforeK = Bulk.Temperature_K;
		const float BeforeJ = Bulk.InternalEnergy_J <= 0.f && BeforeK > 0.f
			? MassKg * Bulk.EnthalpyJPerKgAtTemperature(BeforeK) : Bulk.InternalEnergy_J;
		Material->ApplyVolumetricHeatEnergy(MassKg * Bulk.GetSpecificHeatForPhase(Bulk.Phase) * TempDelta);
		const FName Source = bSupernovaHeat ? FName(TEXT("Supernova")) : FName(TEXT("Star"));
		MagicInjectionJBySource.FindOrAdd(Source) += Bulk.InternalEnergy_J - BeforeJ;
		Temperature = FMath::Clamp(Bulk.Temperature_K, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
		StellarField.Temperature = FMath::Clamp(StellarField.Temperature + (Bulk.Temperature_K - BeforeK),
			RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
	}
	else if (bSupernovaHeat && TempDelta > 0.f)
	{
		const float MassKg = FMath::Max(GetBodyMassKg(), 1e-3f);
		const float RequestedJ = MassKg * MaterialProfile.GetSpecificHeatForPhase(MaterialProfile.Phase) * TempDelta;
		const float ProfileTempBeforeK = MaterialProfile.Temperature_K;
		const float AddedJ = MaterialProfile.AddHeatEnergy(RequestedJ, MassKg);
		const FName SupernovaSource(TEXT("Supernova"));
		MagicInjectionJBySource.FindOrAdd(SupernovaSource) += AddedJ;
		WmsCopperNotifyActor(GetOwner());
		UE_LOG(LogTemp, Display, TEXT("RUNEPHYS: MagicInjectionJ source=Supernova added=%.1f total=%.1f"),
			AddedJ, MagicInjectionJBySource[SupernovaSource]);
		const float EnthalpyDeltaK = MaterialProfile.Temperature_K - ProfileTempBeforeK;
		Temperature = FMath::Clamp(Temperature + EnthalpyDeltaK, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
		StellarField.Temperature = FMath::Clamp(StellarField.Temperature + EnthalpyDeltaK, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
	}
	else
	{
		Temperature = FMath::Clamp(Temperature + TempDelta, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
		StellarField.Temperature = FMath::Clamp(StellarField.Temperature + TempDelta, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
	}
	// G: clamp [0,2] (was 0.05..2) so true zero TimeRate=0 is reachable and stops
	// processes; the 1e-4 guard lives only in TimeRateSafeDivide, never here.
	StellarField.TimeRate = RunePhysicsTuning::TimeRateClamp(StellarField.TimeRate + TimeDelta);
	// H1 (LOG-26): EvaluateStellar already emits per-tick light deltas (Star phase:
	// 500*dt). The extra *DeltaSeconds here was the confirmed double-Dt defect
	// (500*dt^2 per tick); the delta is now accumulated exactly once, linear in dt.
	StellarField.LightFlux = FMath::Max(0.f, StellarField.LightFlux + LightDelta);
	// Phased stellar gravity is a real force applied through the Chaos field
	// controller with a uniform profile (UE 5.8 has no rigid-body SetGravityScale;
	// that API exists only for cloth and character movement). StellarField.Gravity
	// stays an unread output, so repeated ticks cannot compound the multiplier.
	// H1-fix (LOG-26, run-20261123-001333): a BlackHole is the gravity WELL
	// (CANON 8, Epic), not a body falling in its own field. Self-applying amp*g
	// launched the hole ~1.4 m out of its own 1 m capture horizon in the first
	// physics frame (amp ~524), so StepBlackHoles never captured the near body
	// and the broadphase lost the horizon pair. The hole keeps its amplified
	// field for capture; self-force is cancelled so the well stays put.
	if (OwnerCharacter.IsValid() || GravityMultiplier <= 1.f
		|| StellarState.CosmicPhase == ECosmicState::BlackHole)
	{
		if (StellarController && bStellarFieldActive) StellarController->Cancel();
		bStellarFieldActive = false;
		StellarAppliedAcceleration = FVector::ZeroVector;
	}
	else if (UPrimitiveComponent* Prim = ResolveSimulatingPrimitive())
	{
		const FVector TargetAcceleration = FVector(0.0f, 0.0f, -static_cast<float>(PhysicalUnits::StandardGravity)) * GravityMultiplier;
		UWorld* World = GetWorld();
		FPhysScene_Chaos* Scene = World ? World->GetPhysicsScene() : nullptr;
		if (Scene && (!bStellarFieldActive || !TargetAcceleration.Equals(StellarAppliedAcceleration, 1e-3f)))
		{
			if (!StellarController) StellarController = new RuneFieldChaos::FController(*Scene);
			RuneFieldSI::FProfile FieldProfile;
			FieldProfile.bUniform = true;
			FieldProfile.UniformAccelerationMPerS2 = { TargetAcceleration.X, TargetAcceleration.Y, TargetAcceleration.Z };
			FieldProfile.WindowStartM = 1.0;
			FieldProfile.CutoffM = 10000.0;
			const FVector CenterCm = Prim->GetComponentLocation();
			TArray<UPrimitiveComponent*> Candidates;
			Candidates.Add(Prim);
			FString Error;
			if (StellarController->Start(FieldProfile, CenterCm, RunePhysicsCompStellarHorizonSeconds, Candidates, Error))
			{
				StellarAppliedAcceleration = TargetAcceleration;
				bStellarFieldActive = true;
			}
		}
	}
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
	FWmsWriteScope WmsAdmission(GetOwner());
	if (!WmsAdmission.Allowed()) return;
	LastStepSeconds = DeltaSeconds;
	// Feature 24: keep the impact-hit binding current (bodies may start simulating
	// long after BeginPlay — the polygon wires AddToActor BEFORE SetSimulatePhysics).
	// Runs before the sleep gate so idle simulating props stay armed.
	EnsureImpactHook();
	if (ImpactCooldownRemaining > 0.f)
	{
		ImpactCooldownRemaining = FMath::Max(0.f, ImpactCooldownRemaining - DeltaSeconds);
	}
	// OWNER universal fracture: the D2 thermal-gradient decision reaches production.
	// ThermalPropagationSubsystem evaluates σ = E·α·ΔT > tensile_strength every
	// thermal tick (UMaterialStateComponent::bThermalShock, CANON §5/§7), but
	// nothing consumed the decision — a plain fire cast heated a granite prop
	// forever without shattering it (owner: "всё ещё не видел осколки"). Route a
	// live gradient fracture through the SAME public stress trigger as tidal/
	// melee. The stress is converted MPa -> shock units (FractureGCShockUnitsPerMPa);
	// bodies without tensile data (MakeWoodProfile etc.) never decide, so gentle
	// warmth and data-less profiles are untouched. Runs before the sleep gate.
	if (!bImpactFractured)
	{
		if (AActor* ThermalOwner = GetOwner())
		{
			if (!ThermalOwner->IsHidden() && !OwnerCharacter.IsValid()
				&& !ThermalOwner->FindComponentByClass<UHealthComponent>())
			{
				if (UMaterialStateComponent* Material = ThermalOwner->FindComponentByClass<UMaterialStateComponent>())
				{
					if (Material->bThermalShock && Material->GetPhase() == EMaterialPhase::Solid)
					{
						const float GradientLoad = Material->GetThermalShockStressPa()
							* 1.0e-6f * FractureGC::FractureGCShockUnitsPerMPa;
						ApplyFractureStress(GradientLoad, ThermalOwner->GetActorLocation(),
							ThermalOwner->GetActorForwardVector());
					}
				}
			}
		}
	}
	const float MaterialImpulseNs = PendingMaterialImpulseNs;
	PendingMaterialImpulseNs = 0.f;
	if (ApplyMaterialImpulse(GetMaterialProfile(), MaterialImpulseNs))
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

void URunePhysicsComponent::AddMagicInjectionJ(FName Source, float Joules)
{
    FWmsWriteScope WmsAdmission(GetOwner());
    if (!WmsAdmission.Allowed()) return;
	if (Source.IsNone() || !FMath::IsFinite(Joules) || Joules == 0.f) return;
	MagicInjectionJBySource.FindOrAdd(Source) += Joules;
	WmsCopperNotifyActor(GetOwner());
}

void URunePhysicsComponent::SetHumidity(float InHumidity)
{
    FWmsWriteScope WmsAdmission(GetOwner());
    if (!WmsAdmission.Allowed()) return;
	Profile.Humidity = FMath::Clamp(InHumidity, 0.f, 1.f);
	WmsCopperNotifyActor(GetOwner());
}

FMaterialProfile& URunePhysicsComponent::GetMaterialProfile()
{
    auto* State=SharedThermalBody();
    return State?State->Profile:MaterialProfile;
}

const FMaterialProfile& URunePhysicsComponent::GetMaterialProfile() const
{
    const auto* State=SharedThermalBody();
    return State?State->Profile:MaterialProfile;
}

UMaterialStateComponent* URunePhysicsComponent::SharedThermalBody() const
{
    static const FName Tag(TEXT("RuneCatalogBody"));
    const auto* Owner=GetOwner();
    return bUsesWorldThermal && Owner && Owner->ActorHasTag(Tag)?
        Owner->FindComponentByClass<UMaterialStateComponent>():nullptr;
}

float URunePhysicsComponent::GetTemperature() const
{
    const auto* State=SharedThermalBody();
    return State?State->Profile.Temperature_K:Temperature;
}

void URunePhysicsComponent::ApplyContactHeatDelta(float DeltaKelvin)
{
    FWmsWriteScope WmsAdmission(GetOwner());
    if (!WmsAdmission.Allowed()) return;
	if(const auto* State=SharedThermalBody())
    {
        Temperature=State->Profile.Temperature_K;
        return;
    }
	if (!FMath::IsFinite(DeltaKelvin) || FMath::Abs(DeltaKelvin) < 1e-8f) return;
	Temperature = FMath::Clamp(Temperature + DeltaKelvin, RunePhysicsTuning::TemperatureMinK, RunePhysicsTuning::TemperatureMaxK);
	bAsleep = false;
	WmsCopperNotifyActor(GetOwner());
}

void URunePhysicsComponent::ApplyContactChargeDelta(float DeltaCharge)
{
    FWmsWriteScope WmsAdmission(GetOwner());
    if (!WmsAdmission.Allowed()) return;
	if (!FMath::IsFinite(DeltaCharge) || FMath::Abs(DeltaCharge) < 1e-8f) return;
	StoredCharge = FMath::Clamp(StoredCharge + DeltaCharge,
		-RunePhysicsTuning::ChargeMax, RunePhysicsTuning::ChargeMax);
	bAsleep = false;
	WmsCopperNotifyActor(GetOwner());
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
    auto& Body=GetMaterialProfile();
    if (Body.bIsMagnetic || Body.ElectricalConductivity > 0.f)
    {
        Body.MagnetizationLevel += ChemTuning::LightningMagnetizationStep;
    }
}

// --- Feature 24: impact fracture for ANY material (data-driven) ---

// Impact gate witness: hit events dispatch POST-solve (PhysScene_Chaos
// DispatchPendingCollisionNotifies), so a body that just dead-stopped already
// reads ~0 live velocity. EnsureImpactHook runs from TickFixedStep in
// TG_PrePhysics and records the velocity the solver is about to consume.
static TMap<TWeakObjectPtr<UPrimitiveComponent>, FVector>& RunePhysicsImpactPreSolveVel()
{
	static TMap<TWeakObjectPtr<UPrimitiveComponent>, FVector> Watch;
	return Watch;
}

float URunePhysicsComponent::ComputeImpactLoad(float MassKg, float ClosingSpeedMs)
{
	if (!FMath::IsFinite(MassKg) || !FMath::IsFinite(ClosingSpeedMs)
		|| MassKg <= 0.f || ClosingSpeedMs <= 0.f)
	{
		return 0.f;
	}
	const float EnergyJ = 0.5f * MassKg * ClosingSpeedMs * ClosingSpeedMs;
	return EnergyJ / ImpactJoulesPerShockUnit;
}

float URunePhysicsComponent::EffectiveImpactThreshold(const FRunePhysicsProfile& InProfile)
{
	// Data-driven: the material's authored threshold (Wood 30 / Stone 50 / Metal 120
	// via FromMaterial) lowered by brittleness — brittle bodies break at less load.
	const float Brittleness = FMath::Clamp(InProfile.MaterialBrittleness, 0.f, 1.f);
	return FMath::Max(0.f, InProfile.FractureThreshold) * (1.f - ImpactBrittlenessScale * Brittleness);
}

void URunePhysicsComponent::EnsureImpactHook()
{
	if (bImpactFractured || OwnerCharacter.IsValid())
	{
		return;
	}
	const AActor* Owner = GetOwner();
	if (!Owner || Owner->IsHidden())
	{
		return;
	}
	UPrimitiveComponent* Prim = ResolveSimulatingPrimitive();
	if (Prim)
	{
		TMap<TWeakObjectPtr<UPrimitiveComponent>, FVector>& Watch = RunePhysicsImpactPreSolveVel();
		Watch.Add(Prim, Prim->GetPhysicsLinearVelocity());
		if (Watch.Num() > 256)
		{
			for (auto It = Watch.CreateIterator(); It; ++It)
			{
				if (!It.Key().IsValid()) { It.RemoveCurrent(); }
			}
		}
	}
	if (Prim && Prim == ImpactBoundPrimitive.Get())
	{
		return;
	}
	ReleaseImpactHook();
	if (!Prim)
	{
		return;
	}
	// Creatures keep the cast damage channel; impact fracture is for objects.
	if (Owner->FindComponentByClass<UHealthComponent>())
	{
		return;
	}
	// Chaos only reports hit events for bodies with the notify flag set.
	Prim->SetNotifyRigidBodyCollision(true);
	Prim->OnComponentHit.AddDynamic(this, &URunePhysicsComponent::HandleImpactHit);
	ImpactBoundPrimitive = Prim;
}

void URunePhysicsComponent::ReleaseImpactHook()
{
	if (UPrimitiveComponent* Prim = ImpactBoundPrimitive.Get())
	{
		Prim->OnComponentHit.RemoveDynamic(this, &URunePhysicsComponent::HandleImpactHit);
	}
	ImpactBoundPrimitive = nullptr;
}

void URunePhysicsComponent::HandleImpactHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
	UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit)
{
	AActor* Owner = GetOwner();
	if (!Owner || !HitComponent || bImpactFractured || Owner->IsHidden())
	{
		return;
	}
	if (OtherActor == Owner || ImpactCooldownRemaining > 0.f)
	{
		return;
	}
	if (!HitComponent->IsSimulatingPhysics())
	{
		return;
	}
	// Liquids/gases do not shatter; the solid material profile is the fracture body.
	if (GetMaterialProfile().Phase != EMaterialPhase::Solid)
	{
		return;
	}
	const float MassKg = FMath::Max(HitComponent->GetMass(), 0.f);
	if (MassKg <= KINDA_SMALL_NUMBER)
	{
		return;
	}
	// Impact gate on the PRE-SOLVE closing velocity v_close = (v_A - v_B) . n.
	// The solver's normal impulse is NOT an impact measure: a support contact
	// supplies m*g*dt every step, so J/m reads ~g*dt independent of mass
	// (177.8kg -> 16, 1050.7kg -> 35.6, 13500kg -> 29). Resting is not an impact.
	const FVector* PreSolveVelCm = RunePhysicsImpactPreSolveVel().Find(HitComponent);
	if (!PreSolveVelCm)
	{
		return;
	}
	const FVector OtherVelCm = (OtherComp && OtherComp->IsSimulatingPhysics())
		? OtherComp->GetPhysicsLinearVelocity() : FVector::ZeroVector;
	const FVector ContactNormal = Hit.ImpactNormal.GetSafeNormal();
	if (ContactNormal.IsNearlyZero())
	{
		return;
	}
	// ImpactNormal points from the other surface toward this body, so an
	// approaching body runs against it.
	const float PreSolveClosingMs = -FVector::DotProduct(*PreSolveVelCm - OtherVelCm, ContactNormal)
		* RunePhysicsTuning::UEMetersPerCentimeter;
	// The witness is sampled in TG_PrePhysics, one step before the contact: a
	// free fall gains g*dt along the contact normal inside that step. Restore
	// only the normal component of gravity (a wall contact gains nothing).
	const float StepS = (LastStepSeconds > KINDA_SMALL_NUMBER) ? LastStepSeconds : (1.f / 60.f);
	const float GravityCmS2 = Owner->GetWorld() ? Owner->GetWorld()->GetGravityZ() : -981.f;
	const float GravityClosingMs = FMath::Max(0.f, -GravityCmS2 * ContactNormal.Z)
		* StepS * RunePhysicsTuning::UEMetersPerCentimeter;
	const float ClosingSpeedMs = PreSolveClosingMs + GravityClosingMs;
	// v_min = 2*g*dt: twice what gravity alone adds in one step, so a
	// support/persistent contact can never qualify as an impact.
	const float MinClosingMs = FMath::Max(ImpactMinClosingSpeedMs,
		2.f * FMath::Abs(GravityCmS2) * RunePhysicsTuning::UEMetersPerCentimeter * StepS);
	if (ClosingSpeedMs < MinClosingMs)
	{
		// Witness for the substitution this gate replaces: J/m on a support
		// contact reads as a "speed" no body actually had. Bounded log.
		const float ImpulseDerivedMs = NormalImpulse.Size() * RunePhysicsTuning::UEMetersPerCentimeter / MassKg;
		static int32 RunePhysicsRestWitnessCount = 0;
		if (ImpulseDerivedMs >= MinClosingMs && RunePhysicsRestWitnessCount < 12)
		{
			++RunePhysicsRestWitnessCount;
			UE_LOG(LogTemp, Display, TEXT("IMPACTGATE-REST %s mass=%.1fkg impulseV=%.2f preSolveV=%.3f min=%.3f -> support, not impact"),
				*Owner->GetName(), MassKg, ImpulseDerivedMs, ClosingSpeedMs, MinClosingMs);
		}
		return;
	}
	const FVector OwnVelMs = *PreSolveVelCm * RunePhysicsTuning::UEMetersPerCentimeter;
	const float EnergyJ = 0.5f * MassKg * ClosingSpeedMs * ClosingSpeedMs;
	const float Load = ComputeImpactLoad(MassKg, ClosingSpeedMs);
	LastImpactSpeedMs = ClosingSpeedMs;
	LastImpactEnergyJ = EnergyJ;
	LastImpactLoad = Load;
	ImpactCooldownRemaining = ImpactCooldownSeconds;
	// Existing deformation channel: ductile materials (metal) accumulate plastic
	// deformation from the impact impulse (kg*m/s) instead of shattering.
	AccumulateMaterialImpulse(MassKg * ClosingSpeedMs);
	const float Threshold = EffectiveImpactThreshold(Profile);
	if (Load <= Threshold + KINDA_SMALL_NUMBER)
	{
		return;
	}
	UWorld* World = Owner->GetWorld();
	if (!World)
	{
		return;
	}
	// Bounded cascades: per-world fracture window + the simulating-body budget.
	const float NowS = World->GetTimeSeconds();
	if (RuneImpactBudgetWorld.Get() != World || NowS - RuneImpactBudgetTimeS >= RuneImpactBudgetWindowS)
	{
		RuneImpactBudgetWorld = World;
		RuneImpactBudgetTimeS = NowS;
		RuneImpactBudgetCount = 0;
	}
	if (RuneImpactBudgetCount >= RuneImpactMaxFracturesPerWindow)
	{
		return;
	}
	if (const UGameInstance* GameInstance = World->GetGameInstance())
	{
		if (const URuneActiveBodyBudget* Budget = GameInstance->GetSubsystem<URuneActiveBodyBudget>())
		{
			if (Budget->GetActiveCount() >= WorldRules::ActiveBodyBudget)
			{
				return;
			}
		}
	}
	const bool bProceduralImpact = SliceRouter::IsProcedural(Owner);
	if (bProceduralImpact && !SliceRouter::TryImpact(Owner, ContactNormal)) { return; }
	++RuneImpactBudgetCount;
	bImpactFractured = true;
	++ImpactFractureCount;
	ReleaseImpactHook();
	if (bProceduralImpact) { return; }
	// GC fragment carrier (scene root + GC component): its pieces live INSIDE
	// this actor, so the production break is an in-place cluster crumble. Hiding
	// the owner would hide the shards, and the re-cut path needs a source static
	// mesh the carrier does not have (RED PIE: carrier hit ground, nothing broke).
	if (UGeometryCollectionComponent* CarrierGc = Owner->FindComponentByClass<UGeometryCollectionComponent>())
	{
		if (FractureGC::FractureGCProductionCrumble(CarrierGc))
		{
			UE_LOG(LogTemp, Display, TEXT("IMPACTFRACTURE %s mass=%.1fkg v=%.2fm/s E=%.0fJ load=%.1f thr=%.1f (GC carrier crumble)"),
				*Owner->GetName(), MassKg, ClosingSpeedMs, EnergyJ, Load, Threshold);
		}
		return;
	}
	// Production fracture signal (same as ApplyThermalShock): hide the source.
	// ARuneVoxelBlock scatters itself off this signal in UpdateVoxelReaction.
	Owner->SetActorHiddenInGame(true);
	if (UPrimitiveComponent* RootPrim = Cast<UPrimitiveComponent>(Owner->GetRootComponent()))
	{
		// Retire the corpse so gravity wells stop pulling an invisible body.
		RootPrim->SetSimulatePhysics(false);
	}
	if (!Cast<ARuneVoxelBlock>(Owner))
	{
		// GC source-mesh fragments primary, voxel source-mesh debris fallback —
		// the SAME production paths as the thermal-shock fracture branch, with
		// live T/Phase/Charge inheritance. Cut aim = travel direction.
		FVector Aim = OwnVelMs.GetSafeNormal();
		if (Aim.IsNearlyZero())
		{
			Aim = -Hit.ImpactNormal.GetSafeNormal();
		}
		if (Aim.IsNearlyZero())
		{
			Aim = FVector::ForwardVector;
		}
		const FVector HitPoint = Hit.ImpactPoint.IsNearlyZero() ? Owner->GetActorLocation() : FVector(Hit.ImpactPoint);
		FractureGC::FRuneGcCutResult GcCut;
		const int32 GcSpawned = FractureGC::FractureGCProductionFracture(Owner, HitPoint, Aim, 4, &GcCut);
		if (GcSpawned <= 0)
		{
			ARuneVoxelBlock::SpawnFractureDebris(Owner, World);
		}
	}
	UE_LOG(LogTemp, Display, TEXT("IMPACTFRACTURE %s mass=%.1fkg v=%.2fm/s E=%.0fJ load=%.1f thr=%.1f"),
		*Owner->GetName(), MassKg, ClosingSpeedMs, EnergyJ, Load, Threshold);
}

// --- OWNER universal fracture: public stress trigger (melee stub) ---
// Shared backend entry for every non-impact stress source: gravity tidal
// tearing (AGravityWellActor), the D2 thermal-gradient decision (TickFixedStep)
// and a future melee weapon. Same data-driven threshold as impact, same
// production fracture paths (GC source-mesh primary, voxel fallback), same
// bounded-cascade budget. Refuses cleanly (no side effects) when the body
// cannot break into parts of itself.
bool URunePhysicsComponent::ApplyFractureStress(float StressLoad, const FVector& HitPoint, const FVector& AimDirection)
{
	// LOG-47: a stress/interact hit importance-wakes the body (FULL sim window).
	MarkInteracted();
	AActor* Owner = GetOwner();
	if (!Owner || Owner->IsHidden() || bImpactFractured || !FMath::IsFinite(StressLoad))
	{
		return false;
	}
	// Creatures keep the cast damage channel; fracture is for objects.
	if (OwnerCharacter.IsValid() || Owner->FindComponentByClass<UHealthComponent>())
	{
		return false;
	}
	// Liquids/gases do not shatter; the solid material profile is the fracture body.
	if (GetMaterialProfile().Phase != EMaterialPhase::Solid)
	{
		return false;
	}
	const bool bVoxelBody = Cast<ARuneVoxelBlock>(Owner) != nullptr;
	if (!bVoxelBody && !SliceRouter::IsProcedural(Owner))
	{
		// Must have a source mesh to break into parts of ITSELF. GC fragment
		// carriers (scene root + GC component) and mesh-less actors refuse here,
		// so a well pulling debris never retires the debris.
		const UStaticMeshComponent* MeshComp = Owner->FindComponentByClass<UStaticMeshComponent>();
		if (!MeshComp || !MeshComp->GetStaticMesh())
		{
			return false;
		}
	}
	const float Threshold = EffectiveImpactThreshold(Profile);
	if (StressLoad <= Threshold + KINDA_SMALL_NUMBER)
	{
		return false;
	}
	UWorld* World = Owner->GetWorld();
	if (!World)
	{
		return false;
	}
	// Bounded cascades: the SAME per-world fracture window + body budget as impact.
	const float NowS = World->GetTimeSeconds();
	if (RuneImpactBudgetWorld.Get() != World || NowS - RuneImpactBudgetTimeS >= RuneImpactBudgetWindowS)
	{
		RuneImpactBudgetWorld = World;
		RuneImpactBudgetTimeS = NowS;
		RuneImpactBudgetCount = 0;
	}
	if (RuneImpactBudgetCount >= RuneImpactMaxFracturesPerWindow)
	{
		return false;
	}
	if (const UGameInstance* GameInstance = World->GetGameInstance())
	{
		if (const URuneActiveBodyBudget* Budget = GameInstance->GetSubsystem<URuneActiveBodyBudget>())
		{
			if (Budget->GetActiveCount() >= WorldRules::ActiveBodyBudget)
			{
				return false;
			}
		}
	}

	FVector Aim = AimDirection.GetSafeNormal();
	if (Aim.IsNearlyZero())
	{
		Aim = FVector::ForwardVector;
	}
	const FVector Point = HitPoint.IsNearlyZero() ? Owner->GetActorLocation() : HitPoint;
	if (SliceRouter::IsProcedural(Owner))
	{
		if (!SliceRouter::TryImpact(Owner, Aim)) { return false; }
	}
	else if (!bVoxelBody)
	{
		// GC source-mesh fragments primary, voxel source-mesh debris fallback —
		// the SAME production paths as the thermal-shock/impact branches, with
		// live T/Phase/Charge inheritance. ProductionFracture retires the hidden
		// source's collision itself on success.
		FractureGC::FRuneGcCutResult GcCut;
		const int32 GcSpawned = FractureGC::FractureGCProductionFracture(Owner, Point, Aim, 4, &GcCut);
		if (GcSpawned <= 0 && !ARuneVoxelBlock::SpawnFractureDebris(Owner, World))
		{
			return false;
		}
	}
	// Voxel blocks scatter themselves off the hidden signal (UpdateVoxelReaction).
	++RuneImpactBudgetCount;
	bImpactFractured = true;
	ReleaseImpactHook();
	Owner->SetActorHiddenInGame(true);
	if (UPrimitiveComponent* RootPrim = Cast<UPrimitiveComponent>(Owner->GetRootComponent()))
	{
		// Retire the corpse so gravity wells stop pulling an invisible body.
		RootPrim->SetSimulatePhysics(false);
	}
	UE_LOG(LogTemp, Display, TEXT("UNIVFRACTURE %s load=%.1f thr=%.1f aim=%s"),
		*Owner->GetName(), StressLoad, Threshold, *Aim.ToString());
	return true;
}

// --- Sim-LOD distance tiers (coordinator assigns; WorldRules tunable) ---

bool URunePhysicsComponent::ValidTierClock(const FBodyStateContainer& State)
{
    if(State.StellarVersion!=0)
    {
        const auto& Star=State.Stellar;
        if(State.StellarVersion!=1 || uint8(Star.CosmicPhase)>uint8(ECosmicState::BlackHole) ||
            Star.PhaseTickCount<0 || Star.PhaseTickCount==MAX_int32 ||
            Star.GeboCastCount<0 || Star.GeboCastCount>MAX_int32-1024 ||
            !FMath::IsFinite(Star.AggregatedMassKg) || Star.AggregatedMassKg<0.f ||
            !FMath::IsFinite(Star.GravityAmplification) || Star.GravityAmplification<0.f ||
            !FMath::IsFinite(Star.SchwarzschildRadiusM) || Star.SchwarzschildRadiusM<0.f ||
            !(Star.StellarPressure>=0.f && Star.StellarPressure<=1.f) ||
            !FMath::IsFinite(State.StellarBaseGravityZ) || State.StellarMagnetic.ContainsNaN() ||
            !FMath::IsFinite(State.StellarK) || State.StellarK<0.f ||
            !FMath::IsFinite(State.StellarLight) || State.StellarLight<0.f ||
            !(State.StellarVoid>=0.f && State.StellarVoid<=1000.f) ||
            !(State.StellarEntropy>=0.f && State.StellarEntropy<=1.f)) return false;
    }
    return State.SimulationTier<=uint8(ESimLodTier::Far) &&
        State.MediumElapsedS>=0.f && State.MediumElapsedS<WorldRules::SimLodMediumTickSeconds &&
        (State.SimulationTier==uint8(ESimLodTier::Medium) || State.MediumElapsedS==0.f) &&
        State.ImportanceRemainingS>=0.f && State.ImportanceRemainingS<=WorldRules::SimLodImportanceWindowSeconds &&
        State.FarHour>=-1;
}

void URunePhysicsComponent::CaptureTierClock(FBodyStateContainer& State) const
{
    State.StellarVersion=1;
    State.Stellar=StellarState;
    State.StellarBaseGravityZ=StellarGravityZ;
    State.StellarK=StellarField.Temperature;
    State.StellarEntropy=StellarField.Entropy;
    State.StellarVoid=StellarField.Void;
    State.StellarLight=StellarField.LightFlux;
    State.StellarMagnetic=StellarField.MagneticField;
    State.SimulationTier=uint8(SimLodTier);
    State.MediumElapsedS=MediumThermalAccum;
    State.ImportanceRemainingS=SimLodImportanceRemaining;
    State.FarHour=LastFarHourIndex;
}

bool URunePhysicsComponent::RestoreTierClock(const FBodyStateContainer& State)
{
    if(!ValidTierClock(State)) return false;
    if(State.StellarVersion==1)
    {
        StellarState=State.Stellar;
        StellarGravityZ=State.StellarBaseGravityZ;
        StellarField.Temperature=State.StellarK;
        StellarField.Entropy=State.StellarEntropy;
        StellarField.Void=State.StellarVoid;
        StellarField.LightFlux=State.StellarLight;
        StellarField.MagneticField=State.StellarMagnetic;
    }
    SimLodTier=ESimLodTier(State.SimulationTier);
    MediumThermalAccum=State.MediumElapsedS;
    SimLodImportanceRemaining=State.ImportanceRemainingS;
    LastFarHourIndex=State.FarHour;
    if(SimLodImportanceRemaining>0.f) bAsleep=false;
    return true;
}

void URunePhysicsComponent::InheritPriority(const URunePhysicsComponent& Source)
{
    SimLodImportanceRemaining=Source.SimLodImportanceRemaining;
    if(SimLodImportanceRemaining>0.f) bAsleep=false;
}

void URunePhysicsComponent::SetSimLodTier(ESimLodTier NewTier)
{
	if (NewTier == SimLodTier) { return; }
    const float Pending=MediumThermalAccum;
	SimLodTier = NewTier;
	MediumThermalAccum = 0.f;
    if(bUsesWorldThermal)
    {
        // Never charge a far body for hours already simulated at a finer tier.
        LastFarHourIndex=-1;
        if(Pending>0.f) StepPassive(Pending);
    }
	// Wake-on-approach: entering full sim re-arms the body immediately.
	if (NewTier == ESimLodTier::Near) { bAsleep = false; }
}

// --- LOG-47 importance wake (cast target / interact) ---

void URunePhysicsComponent::MarkInteracted()
{
	SimLodImportanceRemaining = WorldRules::SimLodImportanceWindowSeconds;
	bAsleep = false;
}

void URunePhysicsComponent::MarkCastTarget()
{
	MarkInteracted();
}

void URunePhysicsComponent::DecaySimLodImportance(float DeltaSeconds)
{
	if (SimLodImportanceRemaining > 0.f)
	{
		SimLodImportanceRemaining = FMath::Max(0.f, SimLodImportanceRemaining - DeltaSeconds);
	}
}

void URunePhysicsComponent::SetSimWind(const FVector& WindUU)
{
	StellarField.Wind = WindUU;
}

void URunePhysicsComponent::TickMediumStep(float DeltaSeconds, URunePhysicsWorldSubsystem* Coordinator)
{
	EnsureImpactHook();
	FWmsWriteScope WmsAdmission(GetOwner());
	if (!WmsAdmission.Allowed()) return;
	// Forces/gravity still apply every step; thermal/phase advance is coarse.
	ApplyLorentzForce(DeltaSeconds, StellarField.MagneticField);
	MediumThermalAccum += DeltaSeconds;
	if (MediumThermalAccum >= WorldRules::SimLodMediumTickSeconds)
	{
		StepPassive(MediumThermalAccum);
		MediumThermalAccum = 0.f;
	}
}

void URunePhysicsComponent::TickFarStep(float DeltaSeconds, URunePhysicsWorldSubsystem* Coordinator)
{
	FWmsWriteScope WmsAdmission(GetOwner());
	if (!WmsAdmission.Allowed()) return;
	UGameTimeSubsystem* Time = GetWorld() ? GetWorld()->GetSubsystem<UGameTimeSubsystem>() : nullptr;
	if (!Time) { return; }
	const double HourSeconds = 3600.0 * WorldRules::SimLodFarTickGameHours;
	const int32 HourIndex = FMath::FloorToInt(Time->GameTimeSeconds / HourSeconds);
	if (LastFarHourIndex < 0) { LastFarHourIndex = HourIndex; return; }
	if (HourIndex <= LastFarHourIndex) { return; }
	const int32 Hours = HourIndex - LastFarHourIndex;
	LastFarHourIndex = HourIndex;
	++FarTickCount;
	// Statistical advance: relax T toward ambient, coarse; near-zero per-frame cost.
    if(const auto* State=SharedThermalBody())
        Temperature=State->Profile.Temperature_K;
    else for (int32 i = 0; i < Hours; ++i)
	{
		Temperature += (AmbientTemperature - Temperature) * 0.5f;
	}
	// LOG-47 wind: FAR bodies get a statistical downwind drift once per game
	// hour instead of a per-step force (semi-static tier).
	if (const URuneWindSubsystem* Wind = GetWorld() ? GetWorld()->GetSubsystem<URuneWindSubsystem>() : nullptr)
	{
		if (const AActor* Owner = GetOwner())
		{
			const FVector WindUU = Wind->GetWindAtPosition(Owner->GetActorLocation());
			if (WindUU.Size() >= WorldRules::WindMinEffectSpeedUU)
			{
				if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(Owner->GetRootComponent()))
				{
					if (Prim->IsSimulatingPhysics())
					{
						const float MassKg = GetBodyMassKg();
						if (MassKg > 0.f)
						{
							Prim->AddImpulse(WindUU * (MassKg * WorldRules::WindFarDriftImpulseScale * Hours), NAME_None, false);
						}
					}
				}
			}
		}
	}
	bAsleep = true;
}
