#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ShallowWaterSubsystem.h"
#include "Runes/WaterSphCore.h"
#include "World/WorldRulesData.h"
#include "RuneShallowWaterSubsystem.generated.h"

class UMaterialStateComponent;
class UTextureRenderTarget2D;
class AWaterBody;
class URuneWaterSplashPresenter;

// Feature 22: outcome of routing a cast impact into the WaterAdvanced shallow-water sim.
UENUM(BlueprintType)
enum class ERuneWaterImpactResult : uint8
{
	Registered = 0,     // handed to UShallowWaterSubsystem::RegisterImpact (real wave/ripple)
	NoSim = 1,          // no UShallowWaterSubsystem in this world. Headless blocker: tests run
	                    // -nullrhi (tools/ue/build_ue.ps1) and ShouldCreateSubsystem gates on
	                    // FApp::CanEverRender (ShallowWaterSubsystem.cpp:148) -> not created.
	NotInitialized = 2, // sim exists but its GPU grid/Niagara is not initialized yet (needs a
	                    // player controller + pawn + the plugin's MPC/NS/NDC assets).
	Frozen = 3,         // every registered water phase source is Solid -> sim stopped, impact refused.
	NoWaterBody = 4,    // the impact probe found no AWaterBody under the point.
	InvalidArgs = 5
};

// LOG-47 SPH tiering: active-area water (near player / recently interacted) runs
// the full shallow-water wave sim + a local Niagara Fluids splash pool; far water
// is semi-static (no per-frame wave advance) until wake-on-interact/approach.
UENUM(BlueprintType)
enum class ERuneFluidLodTier : uint8
{
	Active = 0,     // full shallow-water wave + splash pool eligible
	SemiStatic = 1  // far: last surface kept, no per-frame wave advance
};

// Feature 22 bridge/facade. Plain world subsystem (NOT render-gated) so the phase gate and
// the cast API exist and are testable even headless. The actual GPU sim is
// URuneShallowWaterSimSubsystem below (a concrete UShallowWaterSubsystem). Existing fluid
// gameplay (SetFluid/buoyancy/splash particles) is untouched and keeps working regardless.
// WATER-3a: VFX event snapshot (presentation only, zero mass in the ledger).
// Splash = splash particles granted by wake; CoarsenFines = cap merges;
// Freeze/Thaw = one per facade freeze/thaw call. ConsumeVfxEvents returns the
// delta since the previous consume (future Niagara layer) and resets it.
struct FRuneWaterVfxStats
{
	int32 Splash = 0;
	int32 CoarsenFines = 0;
	int32 Freeze = 0;
	int32 Thaw = 0;
};

UCLASS()
class GAME_API URuneShallowWaterSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	static URuneShallowWaterSubsystem* Get(const UWorld* World);

	// Cast/presentation entry point: real wave instead of a fake shockwave. Phase gate first
	// (frozen water refuses impacts), then forwards to UShallowWaterSubsystem::RegisterImpact,
	// which writes Position/Velocity/Radius into the shallow-water Niagara Data Channel.
	UFUNCTION(BlueprintCallable, Category = "Runes|Water", meta = (WorldContext = "WorldContextObject"))
	static ERuneWaterImpactResult RegisterCastImpact(const UObject* WorldContextObject,
		FVector ImpactPosition, FVector ImpactVelocity, float ImpactRadius);

	// Phase bridge: register the MaterialStateComponent of a water body. Liquid -> sim active;
	// all sources Solid (frozen) -> sim stopped (M_Snow overlay is manifested by the existing
	// MaterialStatePresentationComponent::SetFrozen path); melt back to Liquid -> sim resumes.
	UFUNCTION(BlueprintCallable, Category = "Runes|Water")
	void RegisterPhaseSource(UMaterialStateComponent* Source);

	UFUNCTION(BlueprintCallable, Category = "Runes|Water")
	void UnregisterPhaseSource(UMaterialStateComponent* Source);

	// Convenience for level wiring (PolygonGameMode): find the actor's MaterialStateComponent.
	UFUNCTION(BlueprintCallable, Category = "Runes|Water")
	void RegisterWaterBodyPhase(AActor* WaterActor);

	// Discover AWaterBody actors that carry a MaterialStateComponent and register them.
	UFUNCTION(BlueprintCallable, Category = "Runes|Water")
	void RefreshPhaseSources();

	// True while the sim is allowed to run: any registered source Liquid, or no live sources
	// (polygon water zones without a MaterialStateComponent still simulate).
	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	bool IsLiquidPhaseActive() const;

	// GPU grid setup: ResolutionMaxAxis (default 512) and world extent in cm (default 2000).
	// Writes the ShallowWaterSettings CDO; re-creates RTs if the sim is already initialized.
	UFUNCTION(BlueprintCallable, Category = "Runes|Water")
	void ConfigureGrid(int32 ResolutionMaxAxis, float WorldGridSizeCm);

	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	bool IsSimPresent() const;

	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	bool IsSimInitialized() const;

	// Sim output textures (protected on the engine base; exposed via our concrete subclass).
	// Null when the engine's UBasicShallowWaterSubsystem owns the sim instead of ours.
	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	UTextureRenderTarget2D* GetNormalRT() const;

	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	UTextureRenderTarget2D* GetVelocityRT() const;

	// Number of impacts actually forwarded to the engine sim (real waves registered).
	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	int32 GetForwardedImpactCount() const { return ForwardedImpactCount; }

	// --- LOG-47 SPH tiering (active-area rich fluid, far semi-static) ---

	// Wake-on-interact: a cast/impact keeps the fluid at the position ACTIVE for
	// WorldRules::SimLodImportanceWindowSeconds regardless of player distance.
	UFUNCTION(BlueprintCallable, Category = "Runes|Water")
	void MarkFluidInteracted(FVector Position);

	// Fixed-step decay of the wake window; driven by URunePhysicsWorldSubsystem::
	// StepWorld in production (tests may call it directly).
	void TickFluidLod(float DeltaSeconds);

	// True while any registered water source is in the active area (near the
	// player pawn / origin), or a wake window is running, or no live sources
	// exist (legacy polygon default: simulate).
	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	bool IsFluidActiveArea() const;

	// Per-position tier: active-area or wake-covered water is Active, else SemiStatic.
	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	ERuneFluidLodTier GetFluidTierAt(const FVector& Position) const;

	// Local Niagara Fluids splash pool reservation (GPU particles). Returns the
	// granted count, clamped to WorldRules::SimLodFluidParticleBudget; far /
	// semi-static positions grant 0. These particles are NOT Chaos bodies and
	// never count against WorldRules::ActiveBodyBudget.
	// NOTE: the actual GPU spawn is an RHI-session follow-up (headless -nullrhi
	// cannot run Niagara Fluids GPU sims); this is the tiering gate + pool budget.
	UFUNCTION(BlueprintCallable, Category = "Runes|Water")
	int32 RequestSplashParticles(FVector Position, int32 RequestedCount);

	// Return particles to the pool when a burst's lifetime ends.
	UFUNCTION(BlueprintCallable, Category = "Runes|Water")
	void ReleaseSplashParticles(int32 Count);

	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	int32 GetActiveFluidParticleCount() const { return ActiveFluidParticles; }

	// WATER-3a: VFX budget + counters. The splash pool has its OWN cap (the
	// SimLod fluid particle budget): it is presentation, never an SPH grain cap,
	// so exhausting it must not move ActiveCapLocal/Global or grain mass.
	int32 GetVfxCap() const { return SplashLimit; }
	void SetSplashPressure(int32 Pressure)
	{
		SplashPressure=FMath::Clamp(Pressure,0,2);
		PressureRemainingS=2.f;
	}
	void SetSplashLimit(int32 Limit) { SplashLimit=FMath::Clamp(Limit,0,VfxCap); }
	int32 GetVfxSplashDropped() const { return VfxSplashDropped; }
	FRuneWaterVfxStats GetVfxStats() const;
	FRuneWaterVfxStats ConsumeVfxEvents();

	// WATER-VFX-1 (W3b): Niagara splash feed behind WakeOnBody. Lazily created;
	// presentation only (zero mass in the ledger, budget already spent above
	// via RequestSplashParticles). Plain C++ accessors: the presenter is not a
	// Blueprint type.
	URuneWaterSplashPresenter* GetSplashPresenter() const { return SplashPresenter; }

	// "Null presenter" ops/test hook: water keeps simulating and the splash
	// budget keeps counting; only the Niagara feed is skipped (one Warning).
	void SetSplashPresenterEnabled(bool bEnabled) { bSplashPresenterEnabled = bEnabled; }
	bool IsWorldSimulationActive() const;
	void PrepareLakeSplash();
	void SplashAtSurface(const FVector& Pos,int32 Request);
	int32 ReserveSplashBurst(const FVector& Pos,int32 Request);
	bool IsSplashPresenterEnabled() const { return bSplashPresenterEnabled; }

	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	float GetFluidWakeRemaining() const { return FluidWakeRemaining; }

	// --- WATER-2: SPH coupling to the world (lazy grains, reuse of the LOG-47
	// tier/wake machinery — NO new sim-LOD). The SPH core is pure math; this
	// facade is its only world-facing owner. ---

	// Catalog rest density (single source: EnvNorm::ReferenceFor(Water)).
	// Applied to the SPH core AND its REST volume so buoyancy (which reads the
	// water MaterialState profile from the same catalog row) agrees by
	// construction. Never a second numeric literal.
	static float CatalogWaterDensityKgM3();

	// One SPH core per facade (headless-testable; production may pool per basin).
	WaterSph::FCore& SphCore() { return Sph; }
    // Same owner as the singleton REST reservoir, never a nearby water sample.
    TWeakObjectPtr<class URunePhysicsComponent> ReservoirClock;
    double PendingThawKg() const { return LastDrainedMassKg; }
    void RestoreThawKg(double Kg) { LastDrainedMassKg=Kg; }

	// Wake bridges: real-world triggers -> core notifications AND the existing
	// LOG-47 wake window (MarkFluidInteracted), so tier and grains agree.
	void WakeOnBody(UWorld* World, const FVector& Pos, float SpeedCmS);
	void WakeOnFieldDeposit(UWorld* World, const FVector& Pos, float EnergyJ);
	// Non-waking mirrors (explicit anti-list, same as the core's):
	void NotifySupportRest(const FVector& Pos);
	void NotifyCamera(const FVector& Pos);

	// An explicit source binds the lake transaction to its own thermal body.
	// Moving cells transfer intact. A negative result leaves the patch unchanged.
	int32 DrainSphOnFreeze(const UMaterialStateComponent* Source=nullptr);
	int32 UndrainSphOnThaw(const FVector& Pos, float RadiusCm, const UMaterialStateComponent* Source=nullptr);

	// Sleep/merge in world: core StepSleep already grows Sph.Volume.MassKg and
	// writes SleepToVolume ledger entries. The fluid ledger never replaces
	// Chaos body mass (buoyancy reads SetMassOverrideInKg of bodies - invariant).

	// --- GEN-2l: reflected read-only SPH telemetry (Python/console visibility;
	// no logic, no state change). ---
	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	int32 GetSphGrainCount() const { return Sph.ParticleCount(); }

	// Number of SleepToVolume ledger entries (grains returned to REST).
	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	int32 GetSphSleepEntries() const;

	// REST volume mass in kg (double accumulator, exact).
	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	double GetSphVolumeMassKg() const { return Sph.GetVolume().MassKg; }

	// "splash=N coarsen=N freeze=N thaw=N dropped=N" (VFX counters, zero mass).
	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	FString GetSphVfxStatsString() const;

	UFUNCTION(BlueprintPure, Category = "Runes|Water")
	int32 GetSphMassGuardViolations() const { return Sph.MassConsistencyViolations(); }

private:
	UShallowWaterSubsystem* FindSim() const;

	// Lazily creates the splash presenter; nullptr when disabled (Warning once).
	URuneWaterSplashPresenter* ResolveSplashPresenter();

	// Player pawn location, or origin when no pawn (editor/tests) — same
	// reference as the sim-LOD distance tiers.
	FVector FluidLodReferenceLocation() const;

	UPROPERTY(Transient)
	TArray<TWeakObjectPtr<UMaterialStateComponent>> PhaseSources;

	int32 ForwardedImpactCount = 0;

	// LOG-47 tiering state.
	float FluidWakeRemaining = 0.f;
	FVector FluidWakePosition = FVector::ZeroVector;
	int32 ActiveFluidParticles = 0;
	static constexpr int32 SplashBins=16;
	int32 WakeGrants[SplashBins]={};
	int32 WakeGrantTotal=0;
	int32 WakeBin=0;
	double WakeBinFraction=0.;

	// WATER-2 SPH coupling state (pure math core owned by the facade).
	WaterSph::FCore Sph;

	// WATER-2-LEDGER: mass drained by the last DrainSphOnFreeze (double, exact).
	// UndrainSphOnThaw returns exactly this patch, not a fixed 256-grain quota.
	double LastDrainedMassKg = 0.0;

	// WATER-3a VFX state: presentation counters, zero mass in the ledger.
	static constexpr int32 VfxCap = WorldRules::SimLodFluidParticleBudget;
	int32 SplashLimit=VfxCap;
	int32 SplashPressure=0;
	float PressureRemainingS=0.f;
	int32 VfxSplashGranted = 0;     // splash particles granted by WakeOnBody
	int32 VfxSplashDropped = 0;     // splash requests denied by the pool budget
	FRuneWaterVfxStats VfxConsumed; // last consumed snapshot (delta source)

	// WATER-VFX-1: Niagara feed state (presentation only).
	UPROPERTY(Transient)
	TObjectPtr<URuneWaterSplashPresenter> SplashPresenter;
	bool bSplashPresenterEnabled = true;
	bool bSplashPresenterWarned = false;
};

// Feature 22: concrete shallow-water sim for this game. The engine base is abstract; the
// stock UBasicShallowWaterSubsystem only exists when UseDefaultShallowWaterSubsystem=true in
// config, so we provide our own subclass (the intended extension path). Created only when
// rendering is possible (base ShouldCreateSubsystem), never on dedicated servers.
UCLASS(Transient)
class GAME_API URuneShallowWaterSimSubsystem : public UShallowWaterSubsystem
{
	GENERATED_BODY()
public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual bool IsShallowWaterAllowedToInitialize() const override;
	virtual void PostInitialize() override;
	virtual void Tick(float DeltaTime) override;

	UTextureRenderTarget2D* GetNormalRT() const { return NormalRT; }
	UTextureRenderTarget2D* GetVelocityRT() const { return VelocityRT; }
};