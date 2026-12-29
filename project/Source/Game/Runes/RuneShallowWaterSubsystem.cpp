// Feature 22: real fluid sim bridge to WaterAdvanced (experimental). The engine's
// UShallowWaterSubsystem is abstract; URuneShallowWaterSimSubsystem is our concrete
// instance (GPU shallow-water grid + RegisterImpact via Niagara Data Channel). The facade
// URuneShallowWaterSubsystem is render-independent so phase gating and the cast API work
// headless. Existing fluid gameplay (SetFluid/buoyancy/splash) is not touched.
//
// HEADLESS BLOCKER (documented for the owner): automation runs -nullrhi
// (tools/ue/build_ue.ps1). UShallowWaterSubsystem::ShouldCreateSubsystem
// (ShallowWaterSubsystem.cpp:148) returns false when !FApp::CanEverRender(), so no sim
// subsystem exists in headless tests; RegisterCastImpact then returns NoSim. Real-wave
// verification needs an RHI editor run with a player pawn (InitializeShallowWater also
// requires a valid PlayerController and the plugin's MPC/NS/NDC assets).

#include "RuneShallowWaterSubsystem.h"

#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialProfile.h"
#include "Runes/FieldState.h" // EnvNorm::ReferenceFor - single rho source
#include "Runes/RuneWaterSplashPresenter.h" // WATER-VFX-1 Niagara feed
#include "ShallowWaterSettings.h"
#include "NiagaraComponent.h"
#include "WaterBodyActor.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "World/TerraWorldFrame.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "World/WorldRulesData.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(RuneShallowWaterSubsystem)

bool URuneShallowWaterSubsystem::IsWorldSimulationActive() const
{
    auto* World=GetWorld();
    if(!World || World->GetNetMode()==NM_Client) return false;
#if WITH_DEV_AUTOMATION_TESTS
    if(Sph.bProbeWorldStep) return false;
#endif
    const auto* Frame=FTerraWorldFrame::Get(World);
    return Frame && Frame->CanSimulate() &&
        FParse::Param(FCommandLine::Get(),TEXT("TerraLiveWater"));
}

URuneShallowWaterSubsystem* URuneShallowWaterSubsystem::Get(const UWorld* World)
{
	return World ? World->GetSubsystem<URuneShallowWaterSubsystem>() : nullptr;
}

UShallowWaterSubsystem* URuneShallowWaterSubsystem::FindSim() const
{
	// Base-class lookup returns our concrete subclass (or the stock Basic one if enabled).
	return GetWorld() ? GetWorld()->GetSubsystem<UShallowWaterSubsystem>() : nullptr;
}

ERuneWaterImpactResult URuneShallowWaterSubsystem::RegisterCastImpact(const UObject* WorldContextObject,
	FVector ImpactPosition, FVector ImpactVelocity, float ImpactRadius)
{
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (!World || ImpactPosition.ContainsNaN() || ImpactVelocity.ContainsNaN()
		|| !FMath::IsFinite(ImpactRadius) || ImpactRadius <= 0.f)
	{
		return ERuneWaterImpactResult::InvalidArgs;
	}

	URuneShallowWaterSubsystem* Bridge = Get(World);
	if (!Bridge)
	{
		return ERuneWaterImpactResult::NoSim;
	}

	// Phase gate first: frozen water refuses impacts even when the sim is absent (headless).
	if (!Bridge->IsLiquidPhaseActive())
	{
		return ERuneWaterImpactResult::Frozen;
	}

	// LOG-47 wake-on-interact: the impact promotes the fluid at this position to
	// ACTIVE even when the GPU sim is absent (headless) — the tiering gate must
	// hold regardless of RHI, and the wake decays on the fixed-step clock.
	Bridge->MarkFluidInteracted(ImpactPosition);

	UShallowWaterSubsystem* Sim = World->GetSubsystem<UShallowWaterSubsystem>();
	if (!Sim)
	{
		// Concrete headless blocker: -nullrhi -> !FApp::CanEverRender() -> not created.
		return ERuneWaterImpactResult::NoSim;
	}
	if (!Sim->IsShallowWaterInitialized())
	{
		return ERuneWaterImpactResult::NotInitialized;
	}

	// Mirror the engine's water-body probe (RegisterImpact traces +/-10 cm on
	// GetImpactCollisionChannel) so callers get a real NoWaterBody signal instead of a
	// silent drop. The engine repeats its own trace inside RegisterImpact.
	FHitResult ProbeHit;
	const FVector ProbeOffset(0.f, 0.f, 10.f);
	World->LineTraceSingleByChannel(ProbeHit, ImpactPosition + ProbeOffset, ImpactPosition - ProbeOffset,
		Sim->GetImpactCollisionChannel());
	if (!Cast<AWaterBody>(ProbeHit.GetActor()))
	{
		return ERuneWaterImpactResult::NoWaterBody;
	}

	Sim->RegisterImpact(ImpactPosition, ImpactVelocity, ImpactRadius);
	++Bridge->ForwardedImpactCount;
	return ERuneWaterImpactResult::Registered;
}

// --- LOG-47 SPH tiering: active-area rich fluid, far semi-static ---

FVector URuneShallowWaterSubsystem::FluidLodReferenceLocation() const
{
	if (const UWorld* World = GetWorld())
	{
		if (const APlayerController* PC = World->GetFirstPlayerController())
		{
			if (const APawn* Pawn = PC->GetPawn()) { return Pawn->GetActorLocation(); }
		}
	}
	return FVector::ZeroVector;
}

void URuneShallowWaterSubsystem::MarkFluidInteracted(FVector Position)
{
	FluidWakeRemaining = WorldRules::SimLodImportanceWindowSeconds;
	FluidWakePosition = Position;
}

void URuneShallowWaterSubsystem::TickFluidLod(float DeltaSeconds)
{
	if (!(DeltaSeconds>0.f) || !FMath::IsFinite(DeltaSeconds)) return;
	Sph.CompactLiveReceipts();
	if (SplashPresenter) SplashPresenter->AdvanceSplashes(DeltaSeconds);
	PressureRemainingS=FMath::Max(0.f,PressureRemainingS-DeltaSeconds);
	if (PressureRemainingS==0.f) SplashPressure=0;
	WakeBinFraction+=FMath::Min(1.,double(DeltaSeconds))*SplashBins;
	const int32 ElapsedBins=FMath::FloorToInt(WakeBinFraction);
	WakeBinFraction-=ElapsedBins;
	for (int32 Bin=0;Bin<ElapsedBins;++Bin)
	{
		WakeBin=(WakeBin+1)%SplashBins;
		ActiveFluidParticles-=WakeGrants[WakeBin];
		WakeGrantTotal-=WakeGrants[WakeBin];
		WakeGrants[WakeBin]=0;
	}
	if (FluidWakeRemaining > 0.f)
	{
		FluidWakeRemaining = FMath::Max(0.f, FluidWakeRemaining - DeltaSeconds);
	}
}

bool URuneShallowWaterSubsystem::IsFluidActiveArea() const
{
	if (FluidWakeRemaining > 0.f) { return true; }
	const FVector Reference = FluidLodReferenceLocation();
	bool bAnyLiveSource = false;
	for (const TWeakObjectPtr<UMaterialStateComponent>& Weak : PhaseSources)
	{
		const UMaterialStateComponent* Source = Weak.Get();
		if (!Source || !Source->GetOwner()) { continue; }
		bAnyLiveSource = true;
		if (FVector::Dist(Source->GetOwner()->GetActorLocation(), Reference) < WorldRules::SimLodNearUU)
		{
			return true;
		}
	}
	// No live sources: legacy polygon default — water zones without a
	// MaterialStateComponent still simulate (existing behavior preserved).
	return !bAnyLiveSource;
}

ERuneFluidLodTier URuneShallowWaterSubsystem::GetFluidTierAt(const FVector& Position) const
{
	const FVector Reference = FluidLodReferenceLocation();
	if (FVector::Dist(Position, Reference) < WorldRules::SimLodNearUU)
	{
		return ERuneFluidLodTier::Active;
	}
	if (FluidWakeRemaining > 0.f
		&& FVector::Dist(Position, FluidWakePosition) < WorldRules::SimLodNearUU)
	{
		return ERuneFluidLodTier::Active;
	}
	// With no registered sources the legacy default keeps water active.
	bool bAnyLiveSource = false;
	for (const TWeakObjectPtr<UMaterialStateComponent>& Weak : PhaseSources)
	{
		if (Weak.IsValid()) { bAnyLiveSource = true; break; }
	}
	return bAnyLiveSource ? ERuneFluidLodTier::SemiStatic : ERuneFluidLodTier::Active;
}

int32 URuneShallowWaterSubsystem::RequestSplashParticles(FVector Position, int32 RequestedCount)
{
	if (RequestedCount <= 0) { return 0; }
	if (GetFluidTierAt(Position) != ERuneFluidLodTier::Active) { return 0; }
	const int32 Remaining = FMath::Max(0, GetVfxCap() - ActiveFluidParticles);
	const int32 Granted = FMath::Min(RequestedCount, Remaining);
	ActiveFluidParticles += Granted;
	return Granted;
}

void URuneShallowWaterSubsystem::ReleaseSplashParticles(int32 Count)
{
	if (Count <= 0) { return; }
	ActiveFluidParticles = FMath::Max(0, ActiveFluidParticles - Count);
	for (int32 Offset=1;Offset<=SplashBins && WakeGrantTotal>ActiveFluidParticles;++Offset)
	{
		int32& Grant=WakeGrants[(WakeBin+Offset)%SplashBins];
		const int32 Removed=FMath::Min(Grant,WakeGrantTotal-ActiveFluidParticles);
		Grant-=Removed;
		WakeGrantTotal-=Removed;
	}
}

// --- WATER-2: SPH coupling to the world ---

float URuneShallowWaterSubsystem::CatalogWaterDensityKgM3()
{
	// Single source of truth: the EnvNorm SI catalog row for Water
	// (materials.csv:3031). MakeWaterProfile() and buoyancy read the same row,
	// so SPH rest density, volume density and buoyancy agree by construction.
	return EnvNorm::ReferenceFor(EMaterialType::Water).DensityKgPerM3;
}

void URuneShallowWaterSubsystem::WakeOnBody(UWorld* World, const FVector& Pos, float SpeedCmS)
{
	Sph.Params.RestDensityKgM3 = CatalogWaterDensityKgM3();
	if (Sph.GetVolume().DensityKgM3 <= 0.f)
	{
		WaterSph::FVolume V = Sph.GetVolume();
		V.DensityKgM3 = CatalogWaterDensityKgM3();
		Sph.SetVolume(V);
	}
	// Threshold FIRST: below-threshold body motion is support-rest, it must NOT
	// arm the LOG-47 wake window either (support/camera/presence never wake).
	if (SpeedCmS < Sph.Params.WakeBodySpeedCmS) { return; }
	MarkFluidInteracted(Pos); // existing LOG-47 machinery reused, no new sim-LOD
	Sph.NotifyBodyMotion(SpeedCmS, Pos);
	// WATER-3a: splash VFX (presentation only, zero mass in the ledger). The
	// request scales with body speed; the pool cap is SimLodFluidParticleBudget
	// and is INDEPENDENT of the SPH grain caps.
	const int32 Request = FMath::Clamp(
		FMath::RoundToInt(SpeedCmS / FMath::Max(Sph.Params.WakeBodySpeedCmS, 1.f)), 1, 32);
	const int32 Granted=ReserveSplashBurst(Pos,Request);
	if (Granted > 0)
	{
		// WATER-VFX-1 (W3b): visible splash at the interaction point, driven by
		// the granted VFX count (never mass). Presentation only - the ledger is
		// untouched (SplashPresenterZeroMass asserts the conservation identity).
		if (URuneWaterSplashPresenter* Presenter = ResolveSplashPresenter())
		{
			FVector Surface=Pos;
			const auto& Reservoir=Sph.GetVolume();
			if(Reservoir.Bounds.IsValid && Reservoir.Bounds.IsInside(Pos) &&
				Reservoir.SurfaceZCm>=Reservoir.Bounds.Min.Z && Reservoir.SurfaceZCm<=Reservoir.Bounds.Max.Z)
				Surface.Z=Reservoir.SurfaceZCm;
			if(!Reservoir.bFrozen) Presenter->SpawnSplash(World, Surface, static_cast<float>(Granted));
		}
	}
}

int32 URuneShallowWaterSubsystem::ReserveSplashBurst(const FVector& Pos,int32 Request)
{
	if(Request<=0 || Pos.ContainsNaN()) return 0;
	Request=FMath::Min(Request,URuneWaterSplashPresenter::MaxBurstsPerWake);
	const int32 Divisor=1<<SplashPressure;
	const int32 Granted=RequestSplashParticles(Pos,(Request+Divisor-1)/Divisor);
	WakeGrants[WakeBin]+=Granted;
	WakeGrantTotal+=Granted;
	VfxSplashGranted+=Granted;
	VfxSplashDropped+=Request-Granted;
	return Granted;
}

void URuneShallowWaterSubsystem::SplashAtSurface(const FVector& Pos,int32 Request)
{
    if(!bSplashPresenterEnabled || !GetWorld() || GetWorld()->GetNetMode()==NM_DedicatedServer) return;
    const int32 Count=ReserveSplashBurst(Pos,Request);
    if(Count>0)
        if(auto* FX=ResolveSplashPresenter()) FX->SpawnSplash(GetWorld(),Pos,float(Count));
}

void URuneShallowWaterSubsystem::PrepareLakeSplash()
{
	if (bSplashPresenterEnabled && GetWorld() && GetWorld()->IsGameWorld() && !GetWorld()->IsNetMode(NM_DedicatedServer))
		if(auto* Presenter=ResolveSplashPresenter()) Presenter->Prepare(GetWorld());
}

URuneWaterSplashPresenter* URuneShallowWaterSubsystem::ResolveSplashPresenter()
{
	if (!bSplashPresenterEnabled)
	{
		if (!bSplashPresenterWarned)
		{
			bSplashPresenterWarned = true;
			UE_LOG(LogTemp, Warning,
				TEXT("WaterVfx: splash presenter disabled; water continues without splash VFX"));
		}
		return nullptr;
	}
	if (!SplashPresenter)
	{
		SplashPresenter = NewObject<URuneWaterSplashPresenter>(this);
	}
	return SplashPresenter;
}

void URuneShallowWaterSubsystem::WakeOnFieldDeposit(UWorld* World, const FVector& Pos, float EnergyJ)
{
	(void)World;
	if (EnergyJ < Sph.Params.WakeFieldEnergyJ) { return; }
	MarkFluidInteracted(Pos);
	Sph.NotifyFieldDeposit(EnergyJ, Pos);
}

void URuneShallowWaterSubsystem::NotifySupportRest(const FVector& Pos)
{
	Sph.NotifySupportRest(Pos); // explicit non-wake
}

void URuneShallowWaterSubsystem::NotifyCamera(const FVector& Pos)
{
	Sph.NotifyCamera(Pos); // explicit non-wake
}

int32 URuneShallowWaterSubsystem::DrainSphOnFreeze(const UMaterialStateComponent* Source)
{
	WaterSph::FVolume V = Sph.GetVolume();
	if (V.bFrozen) return 0;
	const float Rho = CatalogWaterDensityKgM3();
	if (V.DensityKgM3 <= 0.f) V.DensityKgM3 = Rho;
	V.bFrozen=true;
	if (!Source)
	{
		for (const auto& Weak:PhaseSources)
		{
			if (Weak.IsValid()) { Source=Weak.Get(); break; }
		}
	}
	if (Source) V.TemperatureK=Source->Profile.Temperature_K;
	if (!FMath::IsFinite(V.TemperatureK) || V.TemperatureK<0.) return -1;
	// Keep already resolved lattice cells even at zero velocity. Re-sampling
	// at thaw would move them and round a partial cell up to another full one.
	const auto& Cells=Sph.GetParticles();
	const bool bMoving=Cells.ContainsByPredicate([](const WaterSph::FParticle& G){return !G.Vel.IsZero();});
	const bool bResolved=!Cells.IsEmpty() && !Cells.ContainsByPredicate([&V](const WaterSph::FParticle& G)
	{
		const double CellKg=V.DensityKgM3*FMath::Cube(double(G.RadiusCm))*1.e-6;
		return FMath::Abs(CellKg-G.MassKg)>CellKg*1.e-6;
	});
	if (bMoving || bResolved)
	{
		const int32 N=Sph.FreezeMovingPatch(V);
		if (N>=0) LastDrainedMassKg=0.;
		return N;
	}
	Sph.Params.RestDensityKgM3=Rho;
	Sph.SetVolume(V);
	double DrainedMass = 0.0;
	int32 Drained = 0;
	TArray<WaterSph::FParticle>& Ps = Sph.GetParticlesMutable();
	for (int32 i = Ps.Num() - 1; i >= 0; --i)
	{
		WaterSph::FParticle& P = Ps[i];
		// Force sleep state; the next StepSleep writes the SleepToVolume ledger
		// entry and grows the REST volume (ledger is core-private by design).
		P.EnergyJ = 0.f;
		P.Vel = FVector::ZeroVector;
		P.CooldownFrames = 0;
		P.LowEnergyFrames = Sph.Params.SleepFramesRequired; // trigger on next StepSleep
		P.TemperatureK = V.TemperatureK; // freeze sets the whole body to the frozen T (carried into the ledger)
		DrainedMass += P.MassKg;
		++Drained;
	}
	// One sleep pass drains all marked grains into the volume + ledger.
	Sph.GetVfxStatsMutable().FreezeEvents += 1; // one per freeze call, not per grain
	Sph.StepSleep(0.f);
	LastDrainedMassKg = DrainedMass;
	return Drained;
}

int32 URuneShallowWaterSubsystem::UndrainSphOnThaw(const FVector& Pos, float RadiusCm, const UMaterialStateComponent* Source)
{
	if (!Sph.IceCells().IsEmpty())
	{
		const int32 N=Sph.ThawMovingPatch(Source ? Source->Profile.Temperature_K : Sph.GetVolume().TemperatureK);
		if (N>0) { MarkFluidInteracted(Pos); Sph.NotifyPhaseTransition(Pos); }
		return N;
	}
	// Melt is owned by the enthalpy -> MaterialState -> Liquid path (Presentation
	// untouched). The SPH side mirrors it: grains come back OUT of the REST volume
	// (reverse of DrainSphOnFreeze). Phase transition is a wake source.
	Sph.Params.RestDensityKgM3 = CatalogWaterDensityKgM3();
	WaterSph::FVolume V = Sph.GetVolume();
	if (V.DensityKgM3 <= 0.f) { V.DensityKgM3 = CatalogWaterDensityKgM3(); }
	V.bFrozen = false; // thaw: latent comes back out of the ledger on wake
    if(Source)
    {
        const double T=Source->Profile.Temperature_K;
        if(!FMath::IsFinite(T) || !(T>0.)) return -1;
        V.TemperatureK=T;
    }
	Sph.SetVolume(V);
	MarkFluidInteracted(Pos);
	Sph.NotifyPhaseTransition(Pos);
	// WATER-2-LEDGER thaw locality: return the DRAINED patch mass, not a fixed
	// 256-grain quota from all of REST. Grains = ceil(drained / m_cell) with
	// m_cell = rho0*dx^3 (dx = near grain radius): 3.0 kg at dx=2 cm -> 375
	// grains, the remainder stays exactly in the volume. Capped by the global
	// active cap; WakeFromVolume's EnforceCaps coarsens on overflow, mass kept.
	const float Rho = CatalogWaterDensityKgM3();
	const float Dx = Sph.Params.GrainRadiusNearCm;
	const double MCell = static_cast<double>(Rho) * Dx * Dx * Dx * 1e-6;
	int32 MaxGrains = 0;
	if (MCell > 0.0) { MaxGrains = FMath::CeilToInt(FMath::Max(0.0, LastDrainedMassKg) / MCell); }
	MaxGrains = FMath::Min(MaxGrains, Sph.Params.ActiveCapGlobal);
	const double VolBefore = Sph.GetVolume().MassKg;
	const int32 Woke = Sph.WakeFromVolume(Pos, RadiusCm, MaxGrains,LastDrainedMassKg);
	LastDrainedMassKg = FMath::Max(0.0, LastDrainedMassKg - (VolBefore - Sph.GetVolume().MassKg));
	return Woke;
}

FRuneWaterVfxStats URuneShallowWaterSubsystem::GetVfxStats() const
{
	FRuneWaterVfxStats S;
	S.Splash = VfxSplashGranted;
	S.CoarsenFines = Sph.GetVfxStats().CoarsenFines;
	S.Freeze = Sph.GetVfxStats().FreezeEvents;
	S.Thaw = Sph.GetVfxStats().ThawEvents;
	return S;
}

int32 URuneShallowWaterSubsystem::GetSphSleepEntries() const
{
	return Sph.SleepReceiptCount();
}

FString URuneShallowWaterSubsystem::GetSphVfxStatsString() const
{
	const WaterSph::FVfxStats& S = Sph.GetVfxStats();
	return FString::Printf(TEXT("splash=%d coarsen=%d freeze=%d thaw=%d dropped=%d"),
		VfxSplashGranted, S.CoarsenFines, S.FreezeEvents, S.ThawEvents, VfxSplashDropped);
}

FRuneWaterVfxStats URuneShallowWaterSubsystem::ConsumeVfxEvents()
{
	const FRuneWaterVfxStats Now = GetVfxStats();
	FRuneWaterVfxStats Delta;
	Delta.Splash = Now.Splash - VfxConsumed.Splash;
	Delta.CoarsenFines = Now.CoarsenFines - VfxConsumed.CoarsenFines;
	Delta.Freeze = Now.Freeze - VfxConsumed.Freeze;
	Delta.Thaw = Now.Thaw - VfxConsumed.Thaw;
	VfxConsumed = Now;
	return Delta;
}

void URuneShallowWaterSubsystem::RegisterPhaseSource(UMaterialStateComponent* Source)
{
	if (!Source)
	{
		return;
	}
	for (const TWeakObjectPtr<UMaterialStateComponent>& Existing : PhaseSources)
	{
		if (Existing.Get() == Source)
		{
			return;
		}
	}
	PhaseSources.Add(Source);
}

void URuneShallowWaterSubsystem::UnregisterPhaseSource(UMaterialStateComponent* Source)
{
	PhaseSources.RemoveAll([Source](const TWeakObjectPtr<UMaterialStateComponent>& Weak)
	{
		return !Weak.IsValid() || Weak.Get() == Source;
	});
}

void URuneShallowWaterSubsystem::RegisterWaterBodyPhase(AActor* WaterActor)
{
	if (!WaterActor)
	{
		return;
	}
	RegisterPhaseSource(WaterActor->FindComponentByClass<UMaterialStateComponent>());
}

void URuneShallowWaterSubsystem::RefreshPhaseSources()
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	for (TActorIterator<AWaterBody> It(World); It; ++It)
	{
		RegisterWaterBodyPhase(*It);
	}
}

bool URuneShallowWaterSubsystem::IsLiquidPhaseActive() const
{
	bool bAnyLiveSource = false;
	for (const TWeakObjectPtr<UMaterialStateComponent>& Weak : PhaseSources)
	{
		if (const UMaterialStateComponent* Source = Weak.Get())
		{
			bAnyLiveSource = true;
			if (Source->GetPhase() == EMaterialPhase::Liquid)
			{
				return true;
			}
		}
	}
	// No live phase sources: default to liquid so polygon water zones without a
	// MaterialStateComponent still simulate.
	return !bAnyLiveSource;
}

void URuneShallowWaterSubsystem::ConfigureGrid(int32 ResolutionMaxAxis, float WorldGridSizeCm)
{
	UShallowWaterSettings* Settings = GetMutableDefault<UShallowWaterSettings>();
	if (!Settings)
	{
		return;
	}
	Settings->ShallowWaterSimParameters.ResolutionMaxAxis = FMath::Clamp(ResolutionMaxAxis, 1, 4096);
	Settings->ShallowWaterSimParameters.WorldGridSize = FMath::Max(WorldGridSizeCm, 1.f);

	UShallowWaterSubsystem* Sim = FindSim();
	if (Sim && Sim->IsShallowWaterInitialized())
	{
		// RTs were sized at init; rebuild them and re-push parameters to Niagara + MPC.
		Sim->CreateRTs();
		Sim->InitializeParameters();
	}
}

bool URuneShallowWaterSubsystem::IsSimPresent() const
{
	return FindSim() != nullptr;
}

bool URuneShallowWaterSubsystem::IsSimInitialized() const
{
	const UShallowWaterSubsystem* Sim = FindSim();
	return Sim && Sim->IsShallowWaterInitialized();
}

UTextureRenderTarget2D* URuneShallowWaterSubsystem::GetNormalRT() const
{
	const URuneShallowWaterSimSubsystem* Sim = Cast<URuneShallowWaterSimSubsystem>(FindSim());
	return Sim ? Sim->GetNormalRT() : nullptr;
}

UTextureRenderTarget2D* URuneShallowWaterSubsystem::GetVelocityRT() const
{
	const URuneShallowWaterSimSubsystem* Sim = Cast<URuneShallowWaterSimSubsystem>(FindSim());
	return Sim ? Sim->GetVelocityRT() : nullptr;
}

// --- URuneShallowWaterSimSubsystem (concrete engine sim) ---

bool URuneShallowWaterSimSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	// If the owner enabled the stock default subsystem in config, defer to it (the facade
	// still bridges to UShallowWaterSubsystem). Otherwise this class owns the sim.
	if (const UShallowWaterSettings* WaterSettings = GetDefault<UShallowWaterSettings>())
	{
		if (WaterSettings->UseDefaultShallowWaterSubsystem)
		{
			return false;
		}
	}
	// Base gates on r.ShallowWater.Enabled, FApp::CanEverRender and dedicated-server.
	return Super::ShouldCreateSubsystem(Outer);
}

bool URuneShallowWaterSimSubsystem::IsShallowWaterAllowedToInitialize() const
{
	// Phase gating happens per-tick below; initialization itself is always wanted.
	return true;
}

void URuneShallowWaterSimSubsystem::PostInitialize()
{
	Super::PostInitialize(); // assigns the Settings CDO
	if (Settings)
	{
		// GPU grid defaults: 512^2 resolution, 2000 cm world extent (overridable via
		// URuneShallowWaterSubsystem::ConfigureGrid before the RTs are created).
		if (Settings->ShallowWaterSimParameters.ResolutionMaxAxis <= 0)
		{
			Settings->ShallowWaterSimParameters.ResolutionMaxAxis = 512;
		}
		if (Settings->ShallowWaterSimParameters.WorldGridSize <= 0.f)
		{
			Settings->ShallowWaterSimParameters.WorldGridSize = 2000.f;
		}
	}
}

void URuneShallowWaterSimSubsystem::Tick(float DeltaTime)
{
	const URuneShallowWaterSubsystem* Bridge = GetWorld() ? GetWorld()->GetSubsystem<URuneShallowWaterSubsystem>() : nullptr;
	if (Bridge && !Bridge->IsLiquidPhaseActive())
	{
		// Frozen: stop the GPU sim. The M_Snow overlay is manifested by the existing
		// MaterialStatePresentationComponent::SetFrozen path; melt back to Liquid resumes
		// Super::Tick, and the next RegisterImpact wakes the grid via its direct tracker.
		if (ShallowWaterNiagaraSimulation && ShallowWaterNiagaraSimulation->IsActive())
		{
			ShallowWaterNiagaraSimulation->Deactivate();
		}
		return;
	}
	if (Bridge && !Bridge->IsFluidActiveArea())
	{
		// LOG-47 SPH tiering: far water is semi-static — no per-frame wave advance.
		// The last simulated surface stays bound to the water materials; the GPU
		// sim is paused. Wake-on-interact (RegisterCastImpact -> MarkFluidInteracted)
		// or player approach resumes Super::Tick, which re-activates the Niagara
		// sim (ShallowWaterSubsystem.cpp:237).
		if (ShallowWaterNiagaraSimulation && ShallowWaterNiagaraSimulation->IsActive())
		{
			ShallowWaterNiagaraSimulation->Deactivate();
		}
		return;
	}
	Super::Tick(DeltaTime);
}