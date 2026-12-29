#pragma once

// Feature 17 (fluid gameplay layer): Archimedes buoyancy for simulating bodies
// inside tagged water volumes. Wood (density < water) floats, stone (> water)
// sinks — the net force follows FMaterialProfile.Density_kgm3, not the mesh name.
// Water volumes are actors tagged FluidWaterVolume (PolygonGameMode wires the
// river/lake surfaces). The visual surface stays Advanced_Auto_Material/M_Lake;
// this component is the gameplay half of the unified fluid stack.

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RuneBuoyancyComponent.generated.h"

class UPrimitiveComponent;
namespace WaterSph { class FCore; class FNeighborGrid; }
class AActor;

UCLASS(ClassGroup=(Runes), meta=(BlueprintSpawnableComponent))
class GAME_API URuneBuoyancyComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    URuneBuoyancyComponent();

    // Actor tag marking a water volume (overlap region, not a blocking surface).
    static const FName WaterVolumeTag;

    // Fallback water density, kg/m^3; a live water MaterialState profile wins.
    UPROPERTY(EditAnywhere, Category="Buoyancy")
    float WaterDensity_kgm3 = 1000.f;

    // Linear drag rate (1/s) applied while submerged, so bodies settle instead
    // of oscillating forever. Scaled by the submerged fraction.
    UPROPERTY(EditAnywhere, Category="Buoyancy")
    float DragRatePerSecond = 2.5f;

    // Lake already has a deduplicated overlap list. No per-body scene scan.
    static void ApplyLakeForces(UPrimitiveComponent* Root,const AActor* Lake,float Fraction,float DeltaSeconds,WaterSph::FCore* Fluid,WaterSph::FNeighborGrid* Grid);

    // Submerged fraction 0..1: vertical overlap of the body bounds with the
    // water volume bounds, normalised by body height (XY overlap required).
    static float ComputeSubmergedFraction(const FBox& BodyBounds, const FBox& WaterBounds);

    // Upward buoyancy acceleration, cm/s^2 (Archimedes): g * rhoWater/rhoBody *
    // submerged fraction. Mass-independent — the body volume is mass/density.
    static float ComputeBuoyancyAccelZ(float BodyDensity_kgm3, float WaterDensity_kgm3,
                                       float SubmergedFraction, float GravityCmS2);

    // Net vertical acceleration, cm/s^2 (buoyancy minus weight). Positive = the
    // body rises (floats), negative = it sinks. This is the density gate.
    static float ComputeNetAccelZ(float BodyDensity_kgm3, float WaterDensity_kgm3,
                                  float SubmergedFraction, float GravityCmS2);

    // One explicit buoyancy step (tests drive this without waiting for the tick).
    void StepBuoyancy(float DeltaSeconds);

    UFUNCTION(BlueprintPure, Category="Buoyancy")
    float GetLastSubmergedFraction() const { return LastSubmergedFraction; }

    UFUNCTION(BlueprintPure, Category="Buoyancy")
    float GetLastBuoyancyAccelZ() const { return LastBuoyancyAccelZ; }

    UFUNCTION(BlueprintPure, Category="Buoyancy")
    bool IsInWater() const { return bInWater; }

    // Runtime factory: creates, registers and returns a buoyancy component on
    // Target (nullptr for invalid targets). Supported opt-in entry point.
    static URuneBuoyancyComponent* AddToActor(AActor* Target);

protected:
    virtual void BeginPlay() override;
    virtual void TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
    UPrimitiveComponent* ResolveBody() const;
    float ResolveBodyDensity() const;
    void RefreshWaterVolumes();

    TArray<TWeakObjectPtr<AActor>> WaterVolumes;
    float RefreshTimerSeconds = 0.f;
    float LastSubmergedFraction = 0.f;
    float LastBuoyancyAccelZ = 0.f;
    bool bInWater = false;
};
