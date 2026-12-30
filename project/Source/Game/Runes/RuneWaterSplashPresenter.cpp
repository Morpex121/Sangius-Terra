// WATER-VFX-1 (W3b): Niagara splash presenter behind the water wake path.
// Presentation only - it never reads or writes the SPH ledger, the grain caps
// or the splash budget; the facade counts Granted/Dropped before calling here.
#include "RuneWaterSplashPresenter.h"
#include "World/TerraSystemLinks.h"
#include "World/TerraWorldFrame.h"

#include "NiagaraComponent.h"
#include "NiagaraFunctionLibrary.h"
#include "NiagaraSystem.h"
#include "Engine/World.h"
#include "Misc/App.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"

namespace TerraSplash
{
	constexpr float EmissionS=.125f;
	constexpr int32 MaxActive=24;

	void SetRate(UNiagaraComponent& Effect,int32 Units,float Seconds=EmissionS)
	{
		static const FName Rate(TEXT("User.SpawnRate"));
		const auto& Params=Effect.GetAsset()->GetExposedParameters();
		if(Params.IndexOf(FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(),Rate))!=INDEX_NONE)
			Effect.SetVariableFloat(Rate,float(Units)/Seconds);
		else if(Params.IndexOf(FNiagaraVariable(FNiagaraTypeDefinition::GetIntDef(),Rate))!=INDEX_NONE)
			Effect.SetVariableInt(Rate,FMath::RoundToInt(float(Units)/Seconds));
	}
}

void URuneWaterSplashPresenter::ConfigureRate(UNiagaraComponent& Effect,int32 Units,float Seconds)
{
	if(Effect.GetAsset() && Units>0 && Seconds>0.f) TerraSplash::SetRate(Effect,Units,Seconds);
}

void URuneWaterSplashPresenter::AdvanceSplashes(float DeltaSeconds)
{
	for(int32 I=Active.Num()-1;I>=0;--I)
	{
		auto& Burst=Active[I];
		auto* Effect=Burst.Component.Get();
		Burst.RemainingS-=DeltaSeconds;
		if(Effect && Burst.RemainingS>0.f) continue;
		if(Effect)
		{
			if(Effect->PoolingMethod==ENCPoolMethod::ManualRelease) Effect->ReleaseToPool();
			else Effect->Deactivate();
		}
		Active.RemoveAtSwap(I,1,EAllowShrinking::No);
	}
}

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
	if (!FMath::IsFinite(Strength) || Strength <= 0.f || Position.ContainsNaN() || (World && World->IsNetMode(NM_DedicatedServer)))
	{
		return 0;
	}
	const int32 Bursts = FMath::Clamp(FMath::CeilToInt(FMath::Min(Strength,float(MaxBurstsPerWake))), 1, MaxBurstsPerWake);
	// Deterministic and RHI-independent: headless automation observes the same
	// dispatch so the gates can assert counts without a renderer. The physical
	// spawn below is skipped under -nullrhi (FApp::CanEverRender false).
	SpawnCount += Bursts;
	LastSplashPosition=Position;
	bHasSplashWorld=World!=nullptr;
	if (!FApp::CanEverRender() || !World)
	{
		CulledCount += Bursts;
		return Bursts;
	}

	if(CachedSystem) Dispatch(World,Position,Bursts);
	else if(!bLoadWarned)
	{
		CulledCount+=PendingUnits;
		PendingUnits=Bursts;
		PendingTime=World->GetTimeSeconds();
		Prepare(World);
	}
	else CulledCount+=Bursts;
	return Bursts;
}

void URuneWaterSplashPresenter::Prepare(UWorld* World)
{
	if(!World || !FApp::CanEverRender() || World->IsNetMode(NM_DedicatedServer)) return;
	if(!CachedSystem && !bLoading && !bLoadWarned)
	{
		bLoading=true;
		const TWeakObjectPtr<UWorld> WeakWorld(World);
		const FSoftObjectPath Path(SplashSystemPath());
		auto Handle=UAssetManager::GetStreamableManager().RequestAsyncLoad(Path,
			FStreamableDelegate::CreateWeakLambda(this,[this,WeakWorld,Path]()
			{
				bLoading=false;
				CachedSystem=Cast<UNiagaraSystem>(Path.ResolveObject());
				auto* TargetWorld=WeakWorld.Get();
				if(!CachedSystem)
				{
					bLoadWarned=true;
					UE_LOG(LogTemp,Warning,TEXT("WaterVfx: missing %s"),SplashSystemPath());
				}
				if(PendingUnits>0 && CachedSystem && TargetWorld && !TargetWorld->bIsTearingDown &&
					TargetWorld->GetTimeSeconds()>=PendingTime && TargetWorld->GetTimeSeconds()-PendingTime<=.25)
					Dispatch(TargetWorld,LastSplashPosition,PendingUnits);
				else CulledCount+=PendingUnits;
				PendingUnits=0;
			}));
		if(!Handle.IsValid())
		{
			bLoading=false;
			bLoadWarned=true;
			CulledCount+=PendingUnits;
			PendingUnits=0;
		}
	}
}

void URuneWaterSplashPresenter::Dispatch(UWorld* World,const FVector& Position,int32 Bursts)
{
	for(auto& Burst:Active)
	{
		auto* Effect=Burst.Component.Get();
		if(!Effect || !Effect->IsActive() || Burst.RemainingS<TerraSplash::EmissionS*.5f ||
			FVector::DistSquared(Effect->GetComponentLocation(),Position)>1600.) continue;
		const int32 Added=FMath::Min(MaxBurstsPerWake-Burst.Units,Bursts);
		Burst.Units+=Added;
		CulledCount+=Bursts-Added;
		if(Added>0) TerraSplash::SetRate(*Effect,Burst.Units);
		return;
	}
	if(Active.Num()<TerraSplash::MaxActive)
	{
        const auto* Frame=FTerraWorldFrame::Get(World);
        const auto Links=Frame?Frame->Links:TSharedPtr<FTerraSystemLinks>();
        constexpr auto Kind=FTerraSystemLinks::EFxKind::Splash;
        if(Links && !Links->AdmitNiagara(World,Kind))
        {
            CulledCount+=Bursts;
            return;
        }
		if(auto* Effect=UNiagaraFunctionLibrary::SpawnSystemAtLocation(World,CachedSystem.Get(),
			Position,FRotator::ZeroRotator,FVector::OneVector,true,false,ENCPoolMethod::ManualRelease))
		{
			TerraSplash::SetRate(*Effect,Bursts);
			auto& Burst=Active.AddDefaulted_GetRef();
			Burst.Component=Effect;
			Burst.RemainingS=TerraSplash::EmissionS;
			Burst.Units=Bursts;
			Effect->Activate(true);
			++PhysicalSpawnCount;
            if(Links) Links->RecordNiagaraStart(Kind);
			return;
		}
	}
	CulledCount+=Bursts;
}
