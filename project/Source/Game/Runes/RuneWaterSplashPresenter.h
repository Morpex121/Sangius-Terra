#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "RuneWaterSplashPresenter.generated.h"

class UNiagaraSystem;
class UNiagaraComponent;
class UWorld;

// WATER-VFX-1 (W3b): Niagara feed for the water wake splash. Presentation only:
// zero mass in the SPH ledger (the facade owns the splash budget via
// RequestSplashParticles / VfxSplashGranted / VfxSplashDropped). One existing
// system asset; the burst count derives from the facade's Granted count, never
// from mass. Headless (-nullrhi) keeps counters deterministic and skips the
// physical spawn - RHI proof is a separate visual gate.
UCLASS()
class GAME_API URuneWaterSplashPresenter : public UObject
{
	GENERATED_BODY()
public:
	// Strength = splash particles granted by the facade for one wake.
	// Returns logical splash units. GetPhysicalSpawnCount tracks Niagara instances.
	int32 SpawnSplash(UWorld* World, const FVector& Position, float Strength);

	static void ConfigureRate(UNiagaraComponent& Effect,int32 Units,float Seconds);
	void Prepare(UWorld* World);
	void AdvanceSplashes(float DeltaSeconds);
	int32 GetSpawnCount() const { return SpawnCount; }
	int32 GetActiveEmitterCount() const { return Active.Num(); }
	FVector GetLastSplashPosition() const { return LastSplashPosition; }
	bool HasSplashWorld() const { return bHasSplashWorld; }
	int32 GetPhysicalSpawnCount() const { return PhysicalSpawnCount; }
	int32 GetCulledCount() const { return CulledCount; }

	// Existing content only (owner rule: no new Niagara assets). Water droplet /
	// spray sprite system from the arrow-trail pack (T_Water_Splash texture).
	static const TCHAR* SplashSystemPath();
	UNiagaraSystem* LoadSplashSystem();

	// Same per-wake ceiling as the facade's splash request clamp.
	static constexpr int32 MaxBurstsPerWake = 32;

private:
	struct FWaterBurst
	{
		TWeakObjectPtr<class UNiagaraComponent> Component;
		float RemainingS=0.f;
		int32 Units=0;
	};
	TArray<FWaterBurst> Active;
	UPROPERTY(Transient)
	TObjectPtr<UNiagaraSystem> CachedSystem;
	FVector LastSplashPosition=FVector::ZeroVector;
	bool bHasSplashWorld=false;
	int32 PendingUnits=0;
	double PendingTime=0.;
	bool bLoading=false;
	void Dispatch(UWorld* World,const FVector& Position,int32 Bursts);
	int32 SpawnCount = 0;
	int32 PhysicalSpawnCount = 0;
	int32 CulledCount = 0;
	bool bLoadWarned = false;
};
