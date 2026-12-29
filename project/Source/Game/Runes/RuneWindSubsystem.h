#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "World/WorldRulesData.h"
#include "RuneWindSubsystem.generated.h"

class URunePhysicsComponent;
class UMaterialParameterCollection;

// LOG-47 wind layer: a THIN reuse of UE wind, not a new sim.
// wind(pos) = (scene wind [AWindDirectionalSource via
// FSceneInterface::GetWindParameters_GameThread] + base override) * zone scale
// + zone base + pressure-gradient (data) + thermal breeze (hot-body gradient)
// + terrain channeling (data axis). Per-zone coefficients live in WorldRules.
//
// Composition (all gated by WorldRules::WindMinEffectSpeedUU so windless worlds
// keep the exact legacy physics):
//  - NEAR bodies: drag force toward wind each fixed step (StepWindPhysics,
//    driven by URunePhysicsWorldSubsystem::StepWorld) + FFieldState::Wind write.
//  - FAR bodies: statistical drift impulse once per game hour (TickFarStep).
//  - Fire spread: downwind assist heat on flammable neighbours of burning
//    bodies. The world frame shares the material spread pulse. Standalone
//    worlds drive StepFireSpreadAssist on their own 0.25 s clock.
//  - Thermal advection: downwind heat carry on contact pairs (StepWorld).
//  - Visual: MPC_Wind_Shared_Data (Wind vector / Speed scalar) each frame.
//
// Unity discipline: RuneWind* helper prefix, qualified enums, no file-scope using.
UCLASS()
class GAME_API URuneWindSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	/** Total wind vector (uu/s) at a world position: scene + zone data + breeze + channeling. */
	UFUNCTION(BlueprintPure, Category = "Runes|Wind")
	FVector GetWindAtPosition(const FVector& Position) const;

	/** Zone assignment: nearest containing sphere wins; unassigned -> "Default". */
	UFUNCTION(BlueprintPure, Category = "Runes|Wind")
	FName GetZoneAtPosition(const FVector& Position) const;

	/** Runtime tuning seam (post-playtest): override a zone's WorldRules coefficients.
	 * Plain C++ (FWindZoneCoefficients is not a USTRUCT; no Blueprint reflection). */
	void SetZoneCoefficients(FName ZoneId, const WorldRules::FWindZoneCoefficients& Coefficients);

	/** Data seam: bind a world region to a zone id (level wiring / tests). */
	UFUNCTION(BlueprintCallable, Category = "Runes|Wind")
	void AssignZoneSphere(FName ZoneId, const FVector& Center, float RadiusUU);

	/** Base wind added to the scene wind. Headless seam: -nullrhi worlds have no
	 * FSceneInterface wind data, so tests/gameplay gusts author the base here. */
	UFUNCTION(BlueprintCallable, Category = "Runes|Wind")
	void SetBaseWindOverride(const FVector& WindUU) { BaseWindOverride = WindUU; }
	FVector GetBaseWindOverride() const { return BaseWindOverride; }

	/** Fire-spread direction bias: 1 + WindFireSpreadBias * dot(windDir, src->dst),
	 * clamped >= 0. 1.0 when wind is below the effect threshold (legacy spread). */
	UFUNCTION(BlueprintPure, Category = "Runes|Wind")
	float GetFireSpreadBias(const FVector& SourceLocation, const FVector& TargetLocation) const;

	/** Fixed-step composition: NEAR drag force + FFieldState wind write. Called by StepWorld. */
	void StepWindPhysics(float DeltaSeconds);

	/** Downwind fire-spread assist (0.25 s cadence). Called by StepWorld. */
	void StepFireSpreadAssist(float DeltaSeconds);
    float DownwindHeatK(const FVector& UnitWind,const FVector& Offset);

	/** Diagnostics: number of downwind assist heat applications. */
	int32 GetFireSpreadAssistCount() const { return FireSpreadAssistCount; }

private:
	/** Scene (UV) wind via FSceneInterface::GetWindParameters_GameThread; zero headless. */
	FVector RuneWindSceneWind(const FVector& Position) const;
	FVector RuneWindThermalBreeze(const FVector& Position, const WorldRules::FWindZoneCoefficients& Zone) const;
	void RuneWindRefreshHotSources();
	void RuneWindUpdateMpc();

	struct FZoneSphere
	{
		FName ZoneId;
		FVector Center = FVector::ZeroVector;
		float RadiusUU = 0.f;
	};
	TArray<FZoneSphere> ZoneSpheres;
	TMap<FName, WorldRules::FWindZoneCoefficients> ZoneOverrides;
	FVector BaseWindOverride = FVector::ZeroVector;

	/** Cached hot-body breeze sources, refreshed once per fixed step. */
	struct FHotSource
	{
		FVector Location = FVector::ZeroVector;
		float DeltaK = 0.f;
	};
	TArray<FHotSource> HotSources;

	float FireSpreadAccumulator = 0.f;
	int32 FireSpreadAssistCount = 0;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialParameterCollection> WindMpc = nullptr;
	bool bMpcLoadAttempted = false;
};