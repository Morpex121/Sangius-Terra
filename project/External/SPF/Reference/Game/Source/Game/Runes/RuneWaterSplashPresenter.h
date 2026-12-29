#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "RuneWaterSplashPresenter.generated.h"

class UNiagaraSystem;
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
	// Returns the number of bursts dispatched (deterministic for equal input).
	int32 SpawnSplash(UWorld* World, const FVector& Position, float Strength);

	int32 GetSpawnCount() const { return SpawnCount; }
	int32 GetPhysicalSpawnCount() const { return PhysicalSpawnCount; }
	int32 GetCulledCount() const { return CulledCount; }

	// Existing content only (owner rule: no new Niagara assets). Water droplet /
	// spray sprite system from the arrow-trail pack (T_Water_Splash texture).
	static const TCHAR* SplashSystemPath();
	UNiagaraSystem* LoadSplashSystem();

	// Same per-wake ceiling as the facade's splash request clamp.
	static constexpr int32 MaxBurstsPerWake = 32;

private:
	TWeakObjectPtr<UNiagaraSystem> CachedSystem;
	int32 SpawnCount = 0;
	int32 PhysicalSpawnCount = 0;
	int32 CulledCount = 0;
	bool bLoadWarned = false;
};
