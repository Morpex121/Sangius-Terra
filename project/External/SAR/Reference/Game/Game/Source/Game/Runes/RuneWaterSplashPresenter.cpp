// WATER-VFX-1 (W3b): Niagara splash presenter behind the water wake path.
// Presentation only - it never reads or writes the SPH ledger, the grain caps
// or the splash budget; the facade counts Granted/Dropped before calling here.
#include "RuneWaterSplashPresenter.h"

#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Engine/World.h"
#include "Misc/App.h"

const TCHAR* URuneWaterSplashPresenter::SplashSystemPath()
{
	return TEXT("/Game/ArrowTrail/FX/NS_ArrowTrail_Water.NS_ArrowTrail_Water");
}

UNiagaraSystem* URuneWaterSplashPresenter::LoadSplashSystem()
{
	if (UNiagaraSystem* Cached = CachedSystem.Get())
	{
		return Cached;
	}
	UNiagaraSystem* Sys = LoadObject<UNiagaraSystem>(nullptr, SplashSystemPath());
	CachedSystem = Sys;
	return Sys;
}

int32 URuneWaterSplashPresenter::SpawnSplash(UWorld* World, const FVector& Position, float Strength)
{
	if (Strength <= 0.f || Position.ContainsNaN())
	{
		return 0;
	}
	const int32 Bursts = FMath::Clamp(FMath::CeilToInt(Strength), 1, MaxBurstsPerWake);
	// Deterministic and RHI-independent: headless automation observes the same
	// dispatch so the gates can assert counts without a renderer. The physical
	// spawn below is skipped under -nullrhi (FApp::CanEverRender false).
	SpawnCount += Bursts;
	if (!FApp::CanEverRender() || !World)
	{
		CulledCount += Bursts;
		return Bursts;
	}

	UNiagaraSystem* Sys = LoadSplashSystem();
	if (!Sys)
	{
		if (!bLoadWarned)
		{
			bLoadWarned = true;
			UE_LOG(LogTemp, Warning, TEXT("WaterVfx: splash system missing at %s; water continues"),
				SplashSystemPath());
		}
		CulledCount += Bursts;
		return Bursts;
	}

	for (int32 i = 0; i < Bursts; ++i)
	{
		// Deterministic ring offset, no RNG: equal wake -> equal visuals.
		// Engine pooling (AutoRelease) reuses finished Niagara components.
		const float Angle = (2.f * PI / static_cast<float>(Bursts)) * static_cast<float>(i);
		const FVector Offset(FMath::Cos(Angle) * 6.f, FMath::Sin(Angle) * 6.f, 0.f);
		if (UNiagaraComponent* Comp = UNiagaraFunctionLibrary::SpawnSystemAtLocation(
			World, Sys, Position + Offset, FRotator::ZeroRotator, FVector(1.f),
			/*bAutoDestroy=*/false, /*bAutoActivate=*/true, ENCPoolMethod::AutoRelease))
		{
			++PhysicalSpawnCount;
		}
	}
	return Bursts;
}
