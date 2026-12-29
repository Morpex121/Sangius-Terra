#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RuneTypes.h"
#include "RunePhysicsTypes.h"
#include "RuneFieldLedgerSI.h"
#include "FieldState.h"
#include "../Materials/MaterialProfile.h"
#include "../Physics/PhysicalUnits.h"
#include "../Physics/StellarPhysics.h"
#include "RunePhysicsComponent.generated.h"

class UHealthComponent;
class AActor;
class UPrimitiveComponent;
class ACharacter;
class URunePhysicsWorldSubsystem;
namespace RuneFieldChaos
{
	class FController;
}

/** Observation payload published once after a cast commits (wire, not instrument:
 *  progression/journal/chronicle consumers subscribe later). */
struct FRuneCastObservation
{
	TArray<FRune> Chain;
	TWeakObjectPtr<AActor> Caster;
	TWeakObjectPtr<AActor> Target;
	FEnvironmentState TargetEnvironment;
	float PredictedTemperatureDelta = 0.f;
	float ActualTemperatureDelta = 0.f;
	float PredictedChargeDelta = 0.f;
	float ActualChargeDelta = 0.f;
	uint8 Speed = 1;
};
DECLARE_MULTICAST_DELEGATE_OneParam(FOnRuneCastObserved, const FRuneCastObservation&);

/** Opt-in rune physics runtime for a single target actor. Holds its own physical state
 * (temperature, charge, statuses) and executes effect packages computed by URuneEffectSolver.
 * World-wide contact exchange and fixed-step ticking are coordinated by URunePhysicsWorldSubsystem. */
UCLASS(ClassGroup = (Runes), meta = (BlueprintSpawnableComponent))
class GAME_API URunePhysicsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URunePhysicsComponent();
	// Out-of-line where RuneFieldChaos::FController is complete (raw-pointer members
	// are deleted explicitly in ReleaseFieldControllers, not by the destructor).
	virtual ~URunePhysicsComponent() override;

	/** Executes one cast: validate -> resistance snapshot -> thermal shock -> heal ->
	 * physical state/impulse -> new statuses. Authority guard for side effects. */
	UFUNCTION(BlueprintCallable, Category = "Runes|Physics")
	FRuneCastOutcome ApplyCast(const TArray<FRune>& Chain, const FRuneCastContext& Context);

	/** True when the cast really changed damage/heal/physics/state; legacy-compatible bool contract. */
	UFUNCTION(BlueprintCallable, Category = "Runes|Physics")
	bool ApplyCastBool(const TArray<FRune>& Chain, const FRuneCastContext& Context);

	/** Fixed logic step: relaxation, decay, DoT, status expiry, force application. */
	void TickFixedStep(float DeltaSeconds, URunePhysicsWorldSubsystem* Coordinator);
	void ApplyLorentzForce(float DeltaSeconds, const FVector& ExternalMagneticField);
	static FVector ComputeLorentzForce(float Charge, const FVector& Velocity, const FVector& MagneticField);
	DECLARE_MULTICAST_DELEGATE(FOnLightningDischarge);
	FOnLightningDischarge OnLightningDischarge;
	DECLARE_MULTICAST_DELEGATE(FOnFracturePressure);
	FOnFracturePressure OnFracturePressure;
	/** Published once after ApplyCast commits; progression/journal consumers subscribe. */
	FOnRuneCastObserved OnRuneCastObserved;
	void AccumulateMaterialImpulse(float ImpulseNs);
	static bool ApplyMaterialImpulse(FMaterialProfile& Material, float ImpulseNs);
	void TickStellarPhysics(float DeltaSeconds);
	void NotifyGeboCast();
	void NotifyGeboRitual(int32 ChainLength);
	void SetStellarInput(float GravityZ, float TemperatureK) { StellarGravityZ = GravityZ; StellarTemperatureK = TemperatureK; }
	float GetStellarGravityZ() const { return StellarGravityZ; }
	const FStellarState& GetStellarState() const { return StellarState; }
	float GetBodyMassKg() const;

	/** --- Feature 24: impact fracture (ANY material, data-driven) ---
	 * A simulating body whose impact kinetic energy exceeds its material's
	 * effective fracture threshold breaks through the SAME production paths as
	 * the thermal-shock branch (GC source-mesh fragments primary, voxel
	 * source-mesh debris fallback, live T/Phase/Charge inheritance). The hook
	 * binds itself to the simulating root's OnComponentHit from TickFixedStep,
	 * so every AddToActor prop (polygon/playroom) is covered without game-mode
	 * edits. Creatures (Health/character) keep the cast damage channel only. */

	/** Kinetic energy (J) normalized to gameplay shock units: 0.5*m*v^2 / 100. */
	static constexpr float ImpactJoulesPerShockUnit = 100.f;
	/** Brittleness lowers the effective threshold: thr * (1 - 0.5*brittleness). */
	static constexpr float ImpactBrittlenessScale = 0.5f;
	/** Contacts slower than this (m/s closing speed) are never fracture loads. */
	static constexpr float ImpactMinClosingSpeedMs = 0.75f;
	/** Per-body re-evaluation cooldown after an impact, seconds (anti-cascade). */
	static constexpr float ImpactCooldownSeconds = 0.1f;

	/** Impact load in gameplay shock units: 0.5 * MassKg * ClosingSpeedMs^2 / ImpactJoulesPerShockUnit. */
	static float ComputeImpactLoad(float MassKg, float ClosingSpeedMs);
	/** Data-driven effective threshold: Profile.FractureThreshold scaled down by MaterialBrittleness. */
	static float EffectiveImpactThreshold(const FRunePhysicsProfile& InProfile);

	/** Diagnostics: last evaluated impact (closing speed >= ImpactMinClosingSpeedMs). */
	float GetLastImpactEnergyJ() const { return LastImpactEnergyJ; }
	float GetLastImpactLoad() const { return LastImpactLoad; }
	float GetLastImpactSpeedMs() const { return LastImpactSpeedMs; }
	int32 GetImpactFractureCount() const { return ImpactFractureCount; }
	bool IsImpactFractured() const { return bImpactFractured; }

	/** --- Sim-LOD distance tiers (WorldRules tunable, post-playtest) --- */
	enum class ESimLodTier : uint8 { Near, Medium, Far };
	ESimLodTier GetSimLodTier() const { return SimLodTier; }
	void SetSimLodTier(ESimLodTier NewTier);
	/** MEDIUM: forces each step, thermal/phase coarse at SimLodMediumTickSeconds. */
	void TickMediumStep(float DeltaSeconds, URunePhysicsWorldSubsystem* Coordinator);
	/** FAR: statistical advance once per SimLodFarTickGameHours game hour. */
	void TickFarStep(float DeltaSeconds, URunePhysicsWorldSubsystem* Coordinator);
	int32 GetFarTickCount() const { return FarTickCount; }

	/** --- LOG-47 importance-aware sim-LOD (WorldRules window, tunable) ---
	 * MarkCastTarget is called by ApplyCast; MarkInteracted by any interaction
	 * (ApplyFractureStress melee/stress seam + future interact wiring). While the
	 * window runs the coordinator promotes the body to FULL regardless of
	 * distance; over-budget demotion never drops it below MEDIUM. */
	UFUNCTION(BlueprintCallable, Category = "Runes|Physics|SimLod")
	void MarkInteracted();
	UFUNCTION(BlueprintCallable, Category = "Runes|Physics|SimLod")
	void MarkCastTarget();
	bool IsSimLodImportant() const { return SimLodImportanceRemaining > 0.f; }
	float GetSimLodImportanceRemaining() const { return SimLodImportanceRemaining; }
	/** Fixed-step decay, driven by StepWorld (world time is frozen headless). */
	void DecaySimLodImportance(float DeltaSeconds);
	/** LOG-47 wind layer: writes FFieldState::Wind (uu/s) for this body. */
	void SetSimWind(const FVector& WindUU);

	/** --- OWNER universal fracture: public stress trigger (melee stub) ---
	 * ANY stress source (future sword hit, gravity tidal tearing, thermal
	 * gradient) feeds StressLoad in gameplay shock units; the data-driven
	 * effective threshold (Profile.FractureThreshold scaled by brittleness,
	 * same as impact) decides. On success the body breaks through the SAME
	 * production paths as the thermal/impact branches (GC source-mesh fragments
	 * primary, voxel source-mesh debris fallback, live T/Phase/Charge
	 * inheritance) and is retired (hidden, simulation stopped). Creatures
	 * (Health/character), non-solid phases, already-broken bodies and actors
	 * without a source static mesh refuse. Returns true when it fractured. */
	UFUNCTION(BlueprintCallable, Category = "Runes|Physics")
	bool ApplyFractureStress(float StressLoad, const FVector& HitPoint, const FVector& AimDirection);

	void SetStellarField(float InGravityZ, float InTemperature, float InEntropy = 0.5f, float InTimeRate = 1.f)
	{
		StellarField.Gravity.Z = InGravityZ;
		StellarField.Temperature = InTemperature;
		StellarField.Entropy = InEntropy;
		StellarField.TimeRate = InTimeRate;
	}
	const FFieldState& GetStellarField() const { return StellarField; }
    static bool ValidClockRates(float ProcessRate,float ActorRate)
    {
        return ProcessRate>=RunePhysicsTuning::TimeRateMin && ProcessRate<=RunePhysicsTuning::TimeRateMax &&
            ActorRate>=0.f && FMath::IsFinite(ActorRate);
    }
    bool RestoreClockRates(float ProcessRate,float ActorRate);
    static bool ValidTierClock(const struct FBodyStateContainer& State);
    void CaptureTierClock(struct FBodyStateContainer& State) const;
    bool RestoreTierClock(const struct FBodyStateContainer& State);
    void InheritPriority(const URunePhysicsComponent& Source);
    // Staged bodies only. Live contact updates must use ApplyContactChargeDelta.
    bool RestoreStoredCharge(float Value);
	float GetStellarVoid() const { return StellarField.Void; }
	float GetStellarEntropy() const { return StellarField.Entropy; }

	/** H1 (LOG-26): PHYSICAL Schwarzschild radius r_s = 2*G*M/c^2, metres (SI).
	 * HUD-only observable; capture keeps using the game horizon GetMagicHorizonM. */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Stellar")
	float GetPhysicalSchwarzschildRadiusM() const { return PhysicalSchwarzschildRadiusM; }

	/** Game capture horizon (MassKg * StellarThresholds::Schwarzschild), metres.
	 * Unchanged gameplay scale; the HUD shows it next to the physical r_s. */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Stellar")
	float GetMagicHorizonM() const { return StellarState.SchwarzschildRadiusM; }

	/** H1 (LOG-21/LOG-26): magic heat injections ledgered per source tag, joules.
	 * Supernova heat routes through FMaterialProfile::AddHeatEnergy and is recorded
	 * here under "Supernova" so the SI heat ledger sees the magical injection. */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics|Stellar")
	float GetMagicInjectionJ(FName Source) const
	{
		const float* Found = MagicInjectionJBySource.Find(Source);
		return Found ? *Found : 0.f;
	}

	// WMS-01C: complete live injection ledger capture/restore (no energy side effects).
	const TMap<FName, float>& GetMagicInjectionJBySource() const { return MagicInjectionJBySource; }
	void SetMagicInjectionJBySource(const TMap<FName, float>& InMap) { MagicInjectionJBySource = InMap; }
	void AddMagicInjectionJ(FName Source, float Joules);
	void SetHumidity(float InHumidity);

	DECLARE_MULTICAST_DELEGATE(FSupernovaDelegate);
	FSupernovaDelegate OnSupernovaTriggered;

	/** Contact heat exchange accumulation from the coordinator. */
	void ApplyContactHeatDelta(float DeltaKelvin);

	/** Diagnostic-only signed contact transfer; does not affect temperature. */
	void RecordContactHeatTransfer(float TransferGameplayEnergy) { LastContactHeatDiagnostics = FRuneContactHeatDiagnostics::Observe(TransferGameplayEnergy); }
	const FRuneContactHeatDiagnostics& GetLastContactHeatDiagnostics() const { return LastContactHeatDiagnostics; }
	/** Last linear momentum observation; async Chaos application is not labeled observed. */
	const FRuneMomentumDiagnostics& GetLastMomentumDiagnostics() const { return LastMomentumDiagnostics; }

	/** Last energy ledger drained from the Chaos gravity-status controller (diagnostics/tests). */
	const RuneFieldStepSI::FLedger& GetLastFieldLedger() const { return LastFieldLedger; }
	/** Sum of support reaction impulses reported by the gravity-status controller, kg*m/s. */
	const FVector& GetFieldReactionImpulseKgMs() const { return FieldReactionImpulseKgMs; }
	/** Terminal (expiry-close) receipts from the gravity-status controller; one per status. */
	uint32 GetFieldTerminalReceipts() const { return FieldTerminalReceipts; }

	/** Cancels and releases both Chaos field controllers (gravity status + stellar field).
	 *  EndPlay calls this; fixture worlds that never route EndPlay must call it before
	 *  world teardown, while the physics scene is still alive. */
	void ReleaseFieldControllers();

	/** Contact charge sink entry point. Design ([design section 5]): contact charge is NEVER
	 * routed into receivers' accumulators, so the coordinator does not call this
	 * for charge today; receivers only take current damage. Kept for the heat-only
	 * contact accumulation contract. */
	void ApplyContactChargeDelta(float DeltaCharge);

	/** --- Read-only state for tests/diagnostics --- */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	float GetTemperature() const;

	/** LOG-44 F4: accumulated Memory echo level (Memory school). */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	float GetMemoryEchoLevel() const { return MemoryEchoLevel; }

	/** LOG-44 F4: remaining Nature regen status time, seconds. */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	float GetRegenTimeRemaining() const { return RegenTimeRemaining; }

	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	float GetStoredCharge() const { return StoredCharge; }

	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	float GetActiveResistance() const { return ActiveResistance; }

	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	float GetGravityDelta() const { return GravityStatusDelta.Z; }

	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	bool IsAsleep() const { return bAsleep; }

	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	int32 GetDroppedTimeSteps() const { return DroppedTimeSteps; }

	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	const FRunePhysicsProfile& GetProfile() const { return Profile; }

	UFUNCTION(BlueprintCallable, Category = "Runes|Physics")
	void SetProfile(const FRunePhysicsProfile& InProfile) { Profile = InProfile; }

	/** LOG-44 debris inheritance (owner playtest): copy the source's LIVE
	 * thermal/charge/material state (physics profile, material profile,
	 * temperature, stored charge) so fracture debris keeps the fractured
	 * target's properties instead of the nominal profile it spawned with.
	 * Null source is a no-op. */
	void InheritThermalState(const URunePhysicsComponent* Source);

	/** Explicit material profile assignment (no mesh-name guessing). */
	UFUNCTION(BlueprintCallable, Category = "Runes|Physics")
	void SetProfileFromMaterial(EMaterialType Material, float Humidity);

	/** Runtime factory: creates, registers and profiles a URunePhysicsComponent on Target.
	 * Returns null for invalid targets. This is the supported opt-in entry point. */
	UFUNCTION(BlueprintCallable, Category = "Runes|Physics")
	static URunePhysicsComponent* AddToActor(AActor* Target, EMaterialType Material, float Humidity);

	/** Manual ambient override, kelvin. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics",
		meta = (ClampMin = "0.0", ClampMax = "3000.0"))
	float AmbientTemperature = RunePhysicsTuning::DefaultAmbientTemperatureK;

	/** Material profile; must be set explicitly by the owner. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes|Physics")
	FRunePhysicsProfile Profile;

	FMaterialProfile& GetMaterialProfile();
	const FMaterialProfile& GetMaterialProfile() const;

	/** Last validated cast only; diagnostic Joule mapping remains explicitly unknown. */
	const FRuneCastEnergyDiagnostics& GetLastCastEnergyDiagnostics() const { return LastCastEnergyDiagnostics; }

	/** Diagnostics counters. */
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Diagnostics")
	int32 DroppedTimeSteps = 0;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Runes|Physics|Diagnostics")
	float LastStepSeconds = 0.0f;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	float PendingMaterialImpulseNs = 0.f;
	FDelegateHandle LightningMaterialHandle;
	void HandleMaterialLightning();
	FRuneCastEnergyDiagnostics LastCastEnergyDiagnostics;
	FRuneContactHeatDiagnostics LastContactHeatDiagnostics;
	FMaterialProfile MaterialProfile;
	FRuneMomentumDiagnostics LastMomentumDiagnostics;
	/** Applies the oriented velocity delta to the target body; returns false when unsupported. */
	bool ApplyKinetics(const FVector& VelocityDeltaMs, const FRuneCastContext& Context, FRuneCastOutcome& Outcome);

	/** Grants or replaces the gravity status; returns false when unsupported (character).
	 *  The status force is applied ONLY by the Chaos field controller owned here —
	 *  no game-thread AddImpulse/AddForce path exists for it. */
	bool ApplyGravityStatus(const FVector& GravityDeltaMs2, FRuneCastOutcome& Outcome);

	/** Thermal shock channel: damage with Health, hide on fracture otherwise.
	 * Context (optional) carries the cast hit point/aim for the GC source-mesh
	 * fracture path; null falls back to the owner location/forward. */
	void ApplyThermalShock(float AttenuatedShock, FRuneCastOutcome& Outcome, const FRuneCastContext* Context = nullptr);

	/** LifeForce heal channel, Step 3A semantics. */
	void ApplyHeal(float HealAmount, FRuneCastOutcome& Outcome);

	/** LOG-44 F2: Death school — necrosis damage from the DeathForce channel. */
	void ApplyDeath(float Damage, FRuneCastOutcome& Outcome);

	/** LOG-44 F2: Space school — sweep blink along the cast direction. */
	void ApplySpace(float DistanceCm, const FRuneCastContext& Context, FRuneCastOutcome& Outcome);

	/** LOG-44 F2: Chaos school — random unstable impulse plus entropy damage. */
	void ApplyChaos(float Intensity, const FRuneCastContext& Context, FRuneCastOutcome& Outcome);

	/** LOG-44 F4: Time school — per-actor time dilation from the TimeRate channel. */
	void ApplyTime(float TimeRateDelta, FRuneCastOutcome& Outcome);

	/** LOG-44 F4: Memory school — echo level plus a temperature snapshot. */
	void ApplyMemory(float MemoryDelta, FRuneCastOutcome& Outcome);

	/** LOG-44 F4: Nature school — grants the heal-over-time regen status. */
	void ApplyNature(FRuneCastOutcome& Outcome);

	/** LOG-44 F3: high runes (TheOne/Chaos/Cosmos) seed stellar phases directly from a cast. */
	void TriggerCosmicFromRune(ERuneId Id);

	/** One fixed sub-step of passive physics: relaxation, decay, DoT, status timers. */
	void StepPassive(float DeltaSeconds);

	/** Drains gravity-status controller outputs: ledger, reaction impulse, terminal receipts. */
	void PollGravityField();

	/** Drains stellar controller outputs and tracks horizon expiry for re-Start. */
	void PollStellarField();

	/** Body that carries field forces: cached simulating primitive, else a simulating root. */
	UPrimitiveComponent* ResolveSimulatingPrimitive() const;

	/** Feature 24: binds OnComponentHit on the simulating root (late simulators
	 * included); re-checked every fixed step, released when the body stops. */
	void EnsureImpactHook();
	void ReleaseImpactHook();
	/** Impact stress gate: kinetic energy vs the material's effective threshold. */
	UFUNCTION()
	void HandleImpactHit(UPrimitiveComponent* HitComponent, AActor* OtherActor,
		UPrimitiveComponent* OtherComp, FVector NormalImpulse, const FHitResult& Hit);

	/** True when temperature/charge deviate from ambient or any status is active. */
	bool HasPhysicalActivity() const;

	/** Owning character, if any (cached weak). */
	TWeakObjectPtr<ACharacter> OwnerCharacter;

	/** Cached simulating primitive (weak; revalidated per use). */
	TWeakObjectPtr<UPrimitiveComponent> SimulatingPrimitive;

	/** Feature 24: primitive currently carrying the impact-hit binding (weak). */
	TWeakObjectPtr<UPrimitiveComponent> ImpactBoundPrimitive;
	/** Remaining per-body impact cooldown, seconds. */
	float ImpactCooldownRemaining = 0.f;
	/** Sim-LOD tier assigned by the coordinator each step (distance from pawn). */
	ESimLodTier SimLodTier = ESimLodTier::Near;
	class UMaterialStateComponent* SharedThermalBody() const;
    bool bUsesWorldThermal=false;
    float MediumThermalAccum = 0.f;
	int32 LastFarHourIndex = -1;
	int32 FarTickCount = 0;
	/** LOG-47: remaining importance window, seconds (fixed-step decay). */
	float SimLodImportanceRemaining = 0.f;
	/** One-shot: the body already broke (impact or ApplyFractureStress trigger);
	 * the corpse is retired. */
	bool bImpactFractured = false;
	int32 ImpactFractureCount = 0;
	float LastImpactEnergyJ = 0.f;
	float LastImpactLoad = 0.f;
	float LastImpactSpeedMs = 0.f;

	/** Chaos controller applying the granted gravity status; the only force path for it.
	 *  Raw pointer: UHT generates the constructor in another TU, so an incomplete-type
	 *  TUniquePtr member would instantiate its deleter there (C4150). Ownership stays
	 *  unique; ReleaseFieldControllers deletes it where the type is complete. */
	RuneFieldChaos::FController* GravityController = nullptr;
	/** Chaos controller applying the phased stellar gravity (world-gravity scaled). */
	RuneFieldChaos::FController* StellarController = nullptr;
	/** Last valid energy ledger drained from the gravity-status controller. */
	RuneFieldStepSI::FLedger LastFieldLedger;
	/** Sum of support reaction impulses from the gravity-status controller, kg*m/s. */
	FVector FieldReactionImpulseKgMs = FVector::ZeroVector;
	/** Terminal receipts from the gravity-status controller; one per granted status. */
	uint32 FieldTerminalReceipts = 0;
	/** Stellar uniform acceleration currently applied via the stellar controller, m/s^2. */
	FVector StellarAppliedAcceleration = FVector::ZeroVector;
	/** True once the stellar controller has a live generation. */
	bool bStellarFieldActive = false;

	/** H1: physical r_s = 2*G*M/c^2 of the aggregated stellar mass, metres (HUD). */
	UPROPERTY(VisibleAnywhere, Category = "Runes|Physics|Stellar")
	float PhysicalSchwarzschildRadiusM = 0.f;

	/** H1: per-source magic injection ledger, joules (key = source tag, e.g. Supernova). */
	UPROPERTY()
	TMap<FName, float> MagicInjectionJBySource;

	/** Stellar inputs and accumulated values use the shared rune field state. */
	FFieldState StellarField;
	FStellarState StellarState;
	float StellarGravityZ = -static_cast<float>(PhysicalUnits::StandardGravity);
	float StellarTemperatureK = 293.15f;

	/** Current stored temperature, kelvin. */
	UPROPERTY(VisibleAnywhere, Category = "Runes|Physics|State")
	float Temperature = RunePhysicsTuning::DefaultAmbientTemperatureK;

	/** Stored electrical charge in gameplay units. */
	UPROPERTY(VisibleAnywhere, Category = "Runes|Physics|State")
	float StoredCharge = 0.0f;

	/** Active temporary resistance (protection). */
	UPROPERTY(VisibleAnywhere, Category = "Runes|Physics|State")
	float ActiveResistance = 0.0f;

	/** Remaining resistance status time, seconds. */
	UPROPERTY(VisibleAnywhere, Category = "Runes|Physics|State")
	float ResistanceTimeRemaining = 0.0f;

	/** Active gravity delta, m/s^2 (world space; Z-dominant from the matrix). */
	FVector GravityStatusDelta = FVector::ZeroVector;

	/** Remaining gravity status time, seconds. */
	UPROPERTY(VisibleAnywhere, Category = "Runes|Physics|State")
	float GravityTimeRemaining = 0.0f;

	/** LOG-44 F4: remaining Nature regen status time, seconds. */
	float RegenTimeRemaining = 0.0f;

	/** LOG-44 F4: Nature regen rate while the status runs, HP/s. */
	float RegenPerSecond = 0.0f;

	/** LOG-44 F4: accumulated Memory echo level. */
	float MemoryEchoLevel = 0.0f;

	/** LOG-44 F4: temperature snapshot taken when the Memory echo was recorded, kelvin. */
	float EchoTemperatureK = 0.0f;

	/** Sleep flag: no passive work while true. */
	UPROPERTY(VisibleAnywhere, Category = "Runes|Physics|State")
	bool bAsleep = true;

	/** True while the coordinator's contact cache holds a pair containing this component
	 * (maintained by RefreshContacts). Gates the residual snap in StepPassive: pair heat
	 * inflow per step can be smaller than SleepSnapTolerance, and snapping would silently
	 * delete that energy every step, breaking contact heat conservation. */
	bool bInContact = false;

	friend class URunePhysicsWorldSubsystem;
};

