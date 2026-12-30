// GEN-2l: the lake as a physically reachable volume. One actor, one
// MaterialState (Water) body with a QueryOnly overlap collider matching the
// water.csv lake (r, depth), Visibility=Block for rune casts - the same
// contract as the laboratory basin (MaterialLabGameMode). No physics
// simulation, no particles until a body enters fast: begin-contact arms the
// existing lake wake (WakeLakePatchFromBody -> facade WakeOnBody + LOCAL ACTIVE
// patch). Contact detection is a per-tick overlap query over the lake column,
// not engine overlap dispatch, so it works identically headless and in PIE.
// Unity discipline: StTerrain prefix, qualified types, no file-scope using.
#pragma once

#include "CoreMinimal.h"

#include "GameFramework/Actor.h"

#include "Terrain/StTerrainLakePatch.h"

#include "StTerrainLakeVolume.generated.h"

class UStaticMeshComponent;
class UProceduralMeshComponent;
enum class ERuneId : uint8;

UCLASS()
class GAME_API AStTerrainLakeVolume : public AActor
{
	GENERATED_BODY()

public:
	AStTerrainLakeVolume();
    static double CylinderFraction(const FBox& Box,const FVector& Center,double Radius,double Bed,double Surface);
    double WetFraction(const FBox& Box) const
    {
        return CylinderFraction(Box,StTerrainLakeCenterCm,StTerrainLakeRadiusCm,StTerrainLakeBedCm,StTerrainLakeSurfaceCm);
    }

	// Builds the collider from the lake (CSV meters -> cm): cylinder of radius r
	// from bed to surface, invisible, and the Water MaterialState body via the
	// basin recipe (UMaterialLabFixture::AttachBody, fracture suppressed).
	void StTerrainLakeConfigure(const StTerrain::FLakeDef& Lake);

	UStaticMeshComponent* GetWaterCollider() const { return WaterCollider; }

	virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    void AdvanceLakeContacts(float WorldDt);
    bool PrepareWaterStep(bool Frozen);

	// Single-rune gameplay entry. The separate whole-body phase path stays
	// available for bulk changes, including the laboratory phase fixture.
	bool ApplyLocalThermalRune(ERuneId Id, const FVector& Hit, const FVector& Direction, float Magnitude = 1.f);
	double GetLocalIceMassKg() const;
    bool FrameLake(class UTerraSystemsSave& S,bool Loading);
	void ApplyStellarHeat(const FVector& Center, float RadiusCm, float HeatK);
	double GetLocalThermalMassKg() const;
	double GetLocalThermalEnergyJ() const { return LocalInjectedJ; }
	double GetLocalReturnedHeatJ() const { return LocalReturnedJ; }
	double GetLocalPendingHeatJ() const { return LocalHeatCarryJ; }
    void DepositBedDissipation(double Joules);
    void DepositContactDissipation(double Joules);
    double GetBedHeatCreditJ() const { return BedHeatCreditJ; }
    double GetContactHeatCreditJ() const { return ContactHeatCreditJ; }

private:
	// One begin-contact of a body inside the lake: reuse the GEN-2h wake (single
	// threshold source: the SPH core's WakeBodySpeedCmS).
	void StTerrainLakeWakeBody(const FVector& PosCm, float SpeedCmS);

	UPROPERTY(VisibleAnywhere)
	TObjectPtr<UStaticMeshComponent> WaterCollider;

	UPROPERTY(Transient)
	TObjectPtr<UStaticMeshComponent> LakeSurface;

	// Sparse surface cells exist only while thermally distinct. Ice meshes
	// are components of this actor, owned by its instance component array.
	struct FLocalLakeCell
	{
		FVector Center = FVector::ZeroVector;
		float MassKg = 0.f;
		float EnergyJ = 0.f;
		float ReferenceJ = 0.f;
		float TemperatureK = 0.f;
		TWeakObjectPtr<UProceduralMeshComponent> Ice;
	};
	TArray<FLocalLakeCell> LocalLakeCells;
	bool DepositLakeEnergy(int32 Index, const FVector& Center, int32 Source, float DeltaK, float StellarJ);
	double LocalInjectedJ = 0.;
	double LocalReturnedJ = 0.;
	double LocalHeatCarryJ = 0.;
    double BedHeatCreditJ=0.;
    double ContactHeatCreditJ=0.;

	// Physical contact is distinct from the magic ledger. Accumulate elapsed
	// proper time and sub-ULP requests only for continuously immersed bodies.
	struct FLakeHeatContact
	{
		double Seconds = 0.;
		double FractionJ = 0.;
	};
	TMap<TWeakObjectPtr<AActor>, FLakeHeatContact> LakeHeatContacts;
    TMap<FName,FVector2D> PendingLakeContacts;
    TSet<FName> PendingImmersion;
    bool bHasImmersionSnapshot=false;
	void ExchangeLakeHeat(AActor* Other, float DeltaSeconds);
    void BookReservoirHeat(double Joules);

	FVector LakeScale = FVector::OneVector;
	FVector LastPatchCm = FVector::ZeroVector;
	bool SyncLakePhase();
	void PulseSurface(FName Parameter, const FVector& Point, bool bCooling = false);

	// Lake geometry in cm, world space (from the CSV row applied at spawn).
	FVector StTerrainLakeCenterCm = FVector::ZeroVector;
	float StTerrainLakeRadiusCm = 0.f;
	float StTerrainLakeBedCm = 0.f;
	float StTerrainLakeSurfaceCm = 0.f;

	// Bodies seen inside the volume on the previous tick (begin-contact edge).
	TSet<TWeakObjectPtr<AActor>> StTerrainLakeInsideBodies;
    bool bLakeEntriesPrimed=false;
};

namespace StTerrain
{
	// Self-contained spawn: actor + collider + Water body, and the lake applied
	// to the facade as its single REST body so contact can wake a LOCAL patch.
	AStTerrainLakeVolume* SpawnLakeVolume(UWorld& World, const FLakeDef& Lake);
}
