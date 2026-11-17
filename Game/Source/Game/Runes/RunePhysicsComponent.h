#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RuneTypes.h"
#include "RunePhysicsTypes.h"
#include "FieldState.h"
#include "../Materials/MaterialProfile.h"
#include "../Physics/StellarPhysics.h"
#include "RunePhysicsComponent.generated.h"

class UHealthComponent;
class UPrimitiveComponent;
class ACharacter;
class URunePhysicsWorldSubsystem;

/** Opt-in rune physics runtime for a single target actor. Holds its own physical state
 * (temperature, charge, statuses) and executes effect packages computed by URuneEffectSolver.
 * World-wide contact exchange and fixed-step ticking are coordinated by URunePhysicsWorldSubsystem. */
UCLASS(ClassGroup = (Runes), meta = (BlueprintSpawnableComponent))
class GAME_API URunePhysicsComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	URunePhysicsComponent();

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
	void AccumulateMaterialImpulse(float ImpulseNs);
	static bool ApplyMaterialImpulse(FMaterialProfile& Material, float ImpulseNs);
	void TickStellarPhysics(float DeltaSeconds);
	void NotifyGeboCast();
	void SetStellarInput(float GravityZ, float TemperatureK) { StellarGravityZ = GravityZ; StellarTemperatureK = TemperatureK; }
	float GetStellarGravityZ() const { return StellarGravityZ; }
	const FStellarState& GetStellarState() const { return StellarState; }
	float GetBodyMassKg() const;
	void SetStellarField(float InGravityZ, float InTemperature, float InEntropy = 0.5f, float InTimeRate = 1.f)
	{
		StellarField.Gravity.Z = InGravityZ;
		StellarField.Temperature = InTemperature;
		StellarField.Entropy = InEntropy;
		StellarField.TimeRate = InTimeRate;
	}
	const FFieldState& GetStellarField() const { return StellarField; }
	float GetStellarVoid() const { return StellarField.Void; }
	float GetStellarEntropy() const { return StellarField.Entropy; }
	DECLARE_MULTICAST_DELEGATE(FSupernovaDelegate);
	FSupernovaDelegate OnSupernovaTriggered;

	/** Contact heat exchange accumulation from the coordinator. */
	void ApplyContactHeatDelta(float DeltaKelvin);

	/** Diagnostic-only signed contact transfer; does not affect temperature. */
	void RecordContactHeatTransfer(float TransferGameplayEnergy) { LastContactHeatDiagnostics = FRuneContactHeatDiagnostics::Observe(TransferGameplayEnergy); }
	const FRuneContactHeatDiagnostics& GetLastContactHeatDiagnostics() const { return LastContactHeatDiagnostics; }
	/** Last linear momentum observation; async Chaos application is not labeled observed. */
	const FRuneMomentumDiagnostics& GetLastMomentumDiagnostics() const { return LastMomentumDiagnostics; }

	/** Contact charge sink entry point. Design ([design section 5]): contact charge is NEVER
	 * routed into receivers' accumulators, so the coordinator does not call this
	 * for charge today; receivers only take current damage. Kept for the heat-only
	 * contact accumulation contract. */
	void ApplyContactChargeDelta(float DeltaCharge);

	/** --- Read-only state for tests/diagnostics --- */
	UFUNCTION(BlueprintPure, Category = "Runes|Physics")
	float GetTemperature() const { return Temperature; }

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

	FMaterialProfile& GetMaterialProfile() { return MaterialProfile; }
	const FMaterialProfile& GetMaterialProfile() const { return MaterialProfile; }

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

	/** Grants or replaces the gravity status; returns false when unsupported (character). */
	bool ApplyGravityStatus(const FVector& GravityDeltaMs2, FRuneCastOutcome& Outcome);

	/** Thermal shock channel: damage with Health, hide on fracture otherwise. */
	void ApplyThermalShock(float AttenuatedShock, FRuneCastOutcome& Outcome);

	/** LifeForce heal channel, Step 3A semantics. */
	void ApplyHeal(float HealAmount, FRuneCastOutcome& Outcome);

	/** One fixed sub-step of passive physics: relaxation, decay, DoT, status timers. */
	void StepPassive(float DeltaSeconds);

	/** Re-applies the gravity-delta acceleration over one fixed step on a simulating body. */
	void ApplyGravityForce(float DeltaSeconds);

	/** True when temperature/charge deviate from ambient or any status is active. */
	bool HasPhysicalActivity() const;

	/** Owning character, if any (cached weak). */
	TWeakObjectPtr<ACharacter> OwnerCharacter;

	/** Cached simulating primitive (weak; revalidated per use). */
	TWeakObjectPtr<UPrimitiveComponent> SimulatingPrimitive;

	/** Stellar inputs and accumulated values use the shared rune field state. */
	FFieldState StellarField;
	FStellarState StellarState;
	float StellarGravityZ = -9.81f;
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

