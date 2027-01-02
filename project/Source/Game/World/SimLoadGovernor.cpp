// SIM-LOAD-C (C2): budget governor implementation. See SimLoadGovernor.h for the
// rules. Only public APIs of the water facade are used; Runes/* is not edited.
#include "World/SimLoadGovernor.h"
#include "World/TerraExactWindow.h"

#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/RuneActiveBodyBudget.h"
#include "World/WorldRulesData.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"

void USimLoadGovernorSubsystem::Tick(float DeltaTime)
{
	(void)DeltaTime; // engine dt is clamped at 125 ms; the real wall interval is authoritative
	const UWorld* World = GetWorld();
	if (!World) { return; }
	// Editor/preview worlds do not represent game frames; only real game worlds feed.
	const EWorldType::Type Type = World->WorldType;
	if (Type != EWorldType::Game && Type != EWorldType::PIE && Type != EWorldType::GamePreview)
	{
		return;
	}
	const double NowSec = FPlatformTime::Seconds();
	const double PrevSec = LastTickRealSec;
	LastTickRealSec = NowSec;
	if (PrevSec < 0.0) { return; }
	const double RealDeltaSec = NowSec - PrevSec;
	if (RealDeltaSec <= 0.0) { return; }
	// Fixed/benchmark frames can carry idle timings from a previous mode.
	const bool bPaced = !FApp::UseFixedTimeStep() && !FApp::IsBenchmarking();
	FeedTimedFrameMs(static_cast<float>(RealDeltaSec * 1000.0),
		bPaced ? static_cast<float>(FApp::GetIdleTime() * 1000.0) : 0.f,
		bPaced ? static_cast<float>(FApp::GetIdleTimeOvershoot() * 1000.0) : 0.f);
}

TStatId USimLoadGovernorSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(USimLoadGovernorSubsystem, STATGROUP_Tickables);
}

void USimLoadGovernorSubsystem::PushSample(float FrameMs)
{
	if (SampleMs.Num() != MaxWindowSamples)
	{
		SampleMs.Init(0.f, MaxWindowSamples);
		SampleTimeSec.Init(0.f, MaxWindowSamples);
		SampleHead = 0;
		SampleCount = 0;
	}
	if (SampleCount == MaxWindowSamples)
	{
		// Ring is full: overwrite the oldest sample.
		SampleMs[SampleHead] = FrameMs;
		SampleTimeSec[SampleHead] = ElapsedSec;
		SampleHead = (SampleHead + 1) % MaxWindowSamples;
		return;
	}
	const int32 Index = (SampleHead + SampleCount) % MaxWindowSamples;
	SampleMs[Index] = FrameMs;
	SampleTimeSec[Index] = ElapsedSec;
	++SampleCount;
}

void USimLoadGovernorSubsystem::FeedFrameMs(float FrameMs)
{
	FeedTimedFrameMs(FrameMs, 0.f, 0.f);
}

void USimLoadGovernorSubsystem::FeedTimedFrameMs(float WallMs, float IdleMs, float OvershootMs)
{
	if (!(WallMs >= 0.f) || !FMath::IsFinite(WallMs) || !FMath::IsFinite(ElapsedSec+WallMs*.001f)) { return; }
	// Engine idle includes scheduler overshoot. Keep that cost and all stalls.
	// An inconsistent timing tuple gets no discount.
	LastWallMs = WallMs;
	LastPacingMs = OvershootMs >= 0.f && OvershootMs <= IdleMs && IdleMs < WallMs
		? IdleMs - OvershootMs : 0.f;
	ElapsedSec += WallMs * 0.001f;
	PushSample(WallMs - LastPacingMs);

	if ((ElapsedSec - LastCensusSec) >= CensusPeriodSeconds)
	{
		LastCensusSec = ElapsedSec;
		RunCensusStep();
	}

	int32 WindowSamples = 0;
	float WindowMs = 0.f;
	LastP95Ms = ComputeWindowP95Ms(WindowSamples, WindowMs);
	LastWindowMs = WindowMs;
	if (WindowSamples < MinWindowFrames) { return; }
	const float EvalDt = ElapsedSec - LastEvalSec;
	if (EvalDt < EvalIntervalSeconds) { return; }
	LastEvalSec = ElapsedSec;
	EvaluateWindow(EvalDt);
}

float USimLoadGovernorSubsystem::ComputeWindowP95Ms(int32& OutSampleCount, float& OutWindowMs) const
{
	OutSampleCount = 0;
	OutWindowMs = 0.f;
	const int32 N = SampleCount;
	if (N <= 0) { return 0.f; }
	// Time window: frames from the last WindowSeconds. When the window holds fewer
	// than MinWindowFrames frames (e.g. 3 fps), the newest MinWindowFrames samples
	// are used regardless of age - a 2 s window cannot hold 8 frames at 3 fps.
	const float MinTimeSec = ElapsedSec - WindowSeconds;
    static const bool UseBins=FParse::Param(FCommandLine::Get(),TEXT("TerraExactP95"));
    TOptional<TerraActivity::FWindow<MaxWindowSamples>> Binned;
    TArray<float> Values;
    if(UseBins) Binned.Emplace();
    else Values.Reserve(N);
	float OldestSec = 0.f;
	float NewestSec = 0.f;
	bool bFirst = true;
	for (int32 i = 0; i < N; ++i)
	{
		const int32 Index = (SampleHead + i) % MaxWindowSamples;
		const float StampSec = SampleTimeSec[Index];
		const bool bInsideWindow = StampSec >= MinTimeSec;
		const bool bAmongNewest = (N - i) <= MinWindowFrames;
		if (!bInsideWindow && !bAmongNewest) { continue; }
        if(UseBins) Binned->Add(SampleMs[Index]);
        else Values.Add(SampleMs[Index]);
		if (bFirst) { OldestSec = StampSec; NewestSec = StampSec; bFirst = false; }
		else
		{
			OldestSec = FMath::Min(OldestSec, StampSec);
			NewestSec = FMath::Max(NewestSec, StampSec);
		}
	}
	OutSampleCount = UseBins ? Binned->Count : Values.Num();
	if (OutSampleCount <= 0) { return 0.f; }
	OutWindowMs = (NewestSec - OldestSec) * 1000.f;
	const int32 Idx = FMath::Clamp(FMath::CeilToInt(0.95f * static_cast<float>(OutSampleCount)) - 1, 0, OutSampleCount - 1);
    if(UseBins) return Binned->Select(Idx);
    Values.Sort();
    return Values[Idx];
}

int32 USimLoadGovernorSubsystem::LiquidStepBudget(int32 Load,double DebtS,double FrameS,bool AgeDebt)
{
    if(!(DebtS>=0. && FrameS>0.) || !FMath::IsFinite(DebtS+FrameS) || Load<0 || Load>MaxLevel) return 0;
    // The existing FIFO owns debt in seconds and persists source epochs.
    // Promote the entire density/force/resolve group, never one kernel.
    // No conversion of arbitrary durations to integers or CFL override.
    int32 Tier=FMath::Min(Load,2);
    if(AgeDebt && DebtS>=2.*FrameS) Tier=FMath::Max(0,Tier-1);
    if(AgeDebt && DebtS>=8.*FrameS) Tier=0;
    return Tier==0?12:Tier==1?6:3;
}

int32 USimLoadGovernorSubsystem::AvailableCutChips() const
{
    const int32 Bodies=FMath::Max(GetActiveBodyCount(),CensusBodies);
    // Reserve both sides before crediting retirement of the parent. Until
    // publication succeeds the original collider must still be available.
    return FMath::Clamp(WorldRules::ActiveBodyBudget-Bodies-2,0,FMath::Max(0,2-Level));
}

int32 USimLoadGovernorSubsystem::GetActiveBodyCount() const
{
	const UWorld* World = GetWorld();
	UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	if (!GI) { return 0; }
	if (URuneActiveBodyBudget* Budget = GI->GetSubsystem<URuneActiveBodyBudget>())
	{
		return Budget->GetActiveCount();
	}
	return 0;
}

void USimLoadGovernorSubsystem::RunCensusStep()
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	if (!bCensusPassActive)
	{
		CensusActors.Reset();
		for (TActorIterator<AActor> It(World); It; ++It)
		{
			CensusActors.Add(*It);
		}
		CensusCursor = 0;
		CensusCompCursor = 0;
		CensusAccum = 0;
		bCensusPassActive = true;
	}

	int32 Examined = 0;
	TArray<UPrimitiveComponent*> Comps;
	while (CensusCursor < CensusActors.Num())
	{
		AActor* Actor = CensusActors[CensusCursor].Get();
		Comps.Reset();
		if (Actor) { Actor->GetComponents<UPrimitiveComponent>(Comps); }
		const int32 Remaining = Comps.Num() - CensusCompCursor;
		const int32 Take = FMath::Min(Remaining, MaxCensusComponentsPerCall - Examined);
		for (int32 i = CensusCompCursor; i < CensusCompCursor + Take; ++i)
		{
			UPrimitiveComponent* Comp = Comps[i];
			if (Comp && Comp->IsSimulatingPhysics()) { ++CensusAccum; }
		}
		Examined += Take;
		CensusCompCursor += Take;
		if (CensusCompCursor < Comps.Num())
		{
			// Per-call budget exhausted mid-actor; resume from the same component.
			break;
		}
		CensusCompCursor = 0;
		++CensusCursor;
	}

	LastCensusExamined = Examined;
	if (CensusCursor < CensusActors.Num())
	{
		++CensusTruncations;
		return;
	}
	CensusBodies = CensusAccum;
	bCensusPassActive = false;
	CensusActors.Reset();
	CensusCursor = 0;
	CensusCompCursor = 0;
	CensusAccum = 0;
}

bool USimLoadGovernorSubsystem::IsOverloaded() const
{
	if (LastP95Ms > FrameBudgetMs) { return true; }
	// Raw-world census closes the blind spot of the budget counter: unregistered
	// StaticMeshActor Chaos bodies never enter URuneActiveBodyBudget.
	if (FMath::Max(GetActiveBodyCount(), CensusBodies) > WorldRules::ActiveBodyBudget) { return true; }
	if (URuneShallowWaterSubsystem* Water = URuneShallowWaterSubsystem::Get(GetWorld()))
	{
		const WaterSph::FCore& Core = Water->SphCore();
		// Grains are measured against the DATA cap, not our reduced one: after a
		// simplification the grains sit exactly ON the reduced cap, and comparing
		// to it would report "overload" forever and skip the calm branch.
		const int32 RefCap = bBaselineCaptured ? BaselineCapLocal : Core.Params.ActiveCapLocal;
		if (RefCap > 0 && Core.ParticleCount() > FMath::RoundToInt(RefCap * GrainPressureFraction))
		{
			return true;
		}
		const int32 VfxCap = WorldRules::SimLodFluidParticleBudget;
		if (VfxCap > 0 && Water->GetActiveFluidParticleCount() >= VfxCap) { return true; }
	}
	return false;
}

void USimLoadGovernorSubsystem::EvaluateWindow(float EvalDt)
{
	if (bCapsDirty) { ApplyCapsForLevel(Level); }
	if (bForced)
	{
		RiseWindows = 0;
		CalmSeconds = 0.f;
		return;
	}

	const bool bOver = IsOverloaded();
	if (bOver)
	{
		++RiseWindows;
		CalmSeconds = 0.f;
	}
	else
	{
		RiseWindows = 0;
		// Calm must be continuous: any evaluation at or above CalmP95Ms restarts
		// the 8 s hold, so a mid-zone sample neither rises nor descends.
		if (LastP95Ms < CalmP95Ms) { CalmSeconds += EvalDt; }
		else { CalmSeconds = 0.f; }
	}

	if (Level >= MaxLevel && bOver) { WarnUnresolved(); }
	else { bOverloadUnresolved = false; }

	const bool bCooldownOk = (ElapsedSec - LastTransitionSec) >= MinSecondsBetweenTransitions;
	if (bCooldownOk && bOver && Level < MaxLevel && RiseWindows >= WindowsToRise)
	{
		TransitionTo(Level + 1);
	}
	else if (bCooldownOk && !bOver && Level > 0 && CalmSeconds >= CalmHoldSeconds)
	{
		TransitionTo(Level - 1);
	}
}

void USimLoadGovernorSubsystem::TransitionTo(int32 NewLevel)
{
	const int32 OldLevel = Level;
	Level = FMath::Clamp(NewLevel, 0, MaxLevel);
	LastTransitionSec = ElapsedSec;
	RiseWindows = 0;
	CalmSeconds = 0.f;
	++TransitionCount;
	ApplyCapsForLevel(Level);
	UE_LOG(LogTemp, Log,
		TEXT("SimLoad: level %d -> %d at t=%.2fs (p95=%.2f ms, transitions=%d)"),
		OldLevel, Level, ElapsedSec, LastP95Ms, TransitionCount);
}

void USimLoadGovernorSubsystem::ApplyCapsForLevel(int32 InLevel)
{
	URuneShallowWaterSubsystem* Water = URuneShallowWaterSubsystem::Get(GetWorld());
	if (!Water)
	{
		bCapsDirty = true;
		return;
	}
	WaterSph::FCore& Core = Water->SphCore();
	if (!bBaselineCaptured)
	{
		BaselineCapLocal = Core.Params.ActiveCapLocal;
		BaselineCapGlobal = Core.Params.ActiveCapGlobal;
		bBaselineCaptured = true;
	}
	float Scale = 1.f;
	if (InLevel >= 2) { Scale = CapScaleLevel2; }
	else if (InLevel == 1) { Scale = CapScaleLevel1; }

	const int32 NewLocal = (Scale == 1.f)
		? BaselineCapLocal : FMath::Max(1, FMath::RoundToInt(BaselineCapLocal * Scale));
	const int32 NewGlobal = (Scale == 1.f)
		? BaselineCapGlobal : FMath::Max(1, FMath::RoundToInt(BaselineCapGlobal * Scale));
	Core.Params.ActiveCapLocal = NewLocal;
	Core.Params.ActiveCapGlobal = NewGlobal;
	// Simplify only: EnforceCaps merges overlapping grains and keeps the ledger
	// (mass conserved); restoring the caps never forces splits.
	if (InLevel > 0) { Core.EnforceCaps(); }
	VfxCapScale = (InLevel >= 2) ? VfxCapScaleLevel2 : 1.f;
	Water->SetSplashLimit(FMath::RoundToInt(WorldRules::SimLodFluidParticleBudget * VfxCapScale));
	bCapsDirty = false;
}

void USimLoadGovernorSubsystem::WarnUnresolved()
{
	if (!bOverloadUnresolved
		|| (ElapsedSec - LastUnresolvedWarnSec) >= UnresolvedWarnPeriodSeconds)
	{
		UE_LOG(LogTemp, Warning,
			TEXT("SimLoad: OVERLOAD UNRESOLVED at level %d (p95=%.2f ms). Ladder exhausted; evidence for the owner, no silent cheat."),
			Level, LastP95Ms);
		LastUnresolvedWarnSec = ElapsedSec;
	}
	bOverloadUnresolved = true;
}

void USimLoadGovernorSubsystem::SetForcedLevel(int32 InLevel)
{
	if (InLevel < 0)
	{
		bForced = false;
		UE_LOG(LogTemp, Log, TEXT("SimLoad.Force: released, level %d stays"), Level);
		return;
	}
	bForced = true;
	ForcedLevel = FMath::Clamp(InLevel, 0, MaxLevel);
	if (ForcedLevel != Level) { TransitionTo(ForcedLevel); }
	UE_LOG(LogTemp, Log, TEXT("SimLoad.Force: level pinned to %d"), ForcedLevel);
}

FString USimLoadGovernorSubsystem::GetStatsString() const
{
	int32 Grains = 0;
	int32 Vfx = 0;
	int32 VfxCap = 0;
	int32 CapLocal = 0;
	int32 CapGlobal = 0;
	int64 Refusals = 0;
	WaterSph::FCoarsenStats Last;
	WaterSph::FWaterWork Wake;
	if (URuneShallowWaterSubsystem* Water = URuneShallowWaterSubsystem::Get(GetWorld()))
	{
		const WaterSph::FCore& Core = Water->SphCore();
		Grains = Core.ParticleCount();
		CapLocal = Core.Params.ActiveCapLocal;
		CapGlobal = Core.Params.ActiveCapGlobal;
		Last = Core.LastCoarsen();
		Wake = Core.Work();
		Refusals = Core.AdmissionRefusals();
		Vfx = Water->GetActiveFluidParticleCount();
		VfxCap = Water->GetVfxCap();
	}
	const int32 Target = FMath::Min(CapLocal, CapGlobal);
	const bool bCurrent = !Last.bStale && Last.After == Grains && Last.Target == Target;
	return FString::Printf(
		TEXT("level=%d p95=%.2f bodies=%d grains=%d vfx=%d/%d census=%d census_trunc=%d window_ms=%.0f caps=%d/%d vfxScale=%.2f transitions=%d forced=%d hard=%d target=%d overTarget=%d unresolved=%d pending=%d indexUnavailable=%d admissionRefusals=%lld lastMerges=%d lastRejected=%d lastExhausted=%d searchStale=%d coveredRows=%d coveredVisits=%lld wall_ms=%.2f pacing_ms=%.2f active_ms=%.2f wake_requests=%lld hits=%lld unique_hits=%lld repeat_hits=%lld unclassified_hits=%lld writes_saved=%lld"),
		Level, LastP95Ms, GetActiveBodyCount(), Grains, Vfx, VfxCap,
		CensusBodies, CensusTruncations, LastWindowMs,
		CapLocal, CapGlobal, VfxCapScale, TransitionCount, bForced ? 1 : 0,
		WaterSph::FCore::HardParticleLimit, Target, Grains > Target, bCurrent && Last.Unresolved(),
		bCurrent && Last.bExhausted, bCurrent && Last.bIndexUnavailable, Refusals,
		Last.Merges, Last.Rejected, Last.bExhausted, !bCurrent && Grains>Target,
		bCurrent ? Last.CoveredRows : 0, bCurrent ? Last.CoveredVisits : 0ll,
		LastWallMs, LastPacingMs, LastWallMs-LastPacingMs,
		Wake.WakeRequests, Wake.Hits, Wake.UniqueHits, Wake.RepeatHits, Wake.UnclassifiedHits, Wake.RedundantWrites);
}

namespace SimLoad
{
	void ConsoleStats(const TArray<FString>& Args, UWorld* World)
	{
		(void)Args;
		if (!World)
		{
			UE_LOG(LogTemp, Warning, TEXT("SimLoad.Stats: no world context"));
			return;
		}
		const USimLoadGovernorSubsystem* Gov = World->GetSubsystem<USimLoadGovernorSubsystem>();
		if (!Gov)
		{
			UE_LOG(LogTemp, Warning, TEXT("SimLoad.Stats: governor subsystem absent"));
			return;
		}
		UE_LOG(LogTemp, Log, TEXT("SimLoad.Stats: %s"), *Gov->GetStatsString());
	}

	void ConsoleForce(const TArray<FString>& Args, UWorld* World)
	{
		if (!World)
		{
			UE_LOG(LogTemp, Warning, TEXT("SimLoad.Force: no world context"));
			return;
		}
		USimLoadGovernorSubsystem* Gov = World->GetSubsystem<USimLoadGovernorSubsystem>();
		if (!Gov)
		{
			UE_LOG(LogTemp, Warning, TEXT("SimLoad.Force: governor subsystem absent"));
			return;
		}
		if (Args.Num() == 0)
		{
			UE_LOG(LogTemp, Warning, TEXT("SimLoad.Force: usage SimLoad.Force <0..3>, -1 releases"));
			return;
		}
		Gov->SetForcedLevel(FCString::Atoi(*Args[0]));
	}
}

static FAutoConsoleCommandWithWorldAndArgs GSimLoadStatsCommand(
	TEXT("SimLoad.Stats"),
	TEXT("Log the sim-load governor level, p95 frame time, body census, grain/VFX counters."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SimLoad::ConsoleStats));

static FAutoConsoleCommandWithWorldAndArgs GSimLoadForceCommand(
	TEXT("SimLoad.Force"),
	TEXT("SimLoad.Force <0..3> pins the governor level for PIE verification; -1 releases."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SimLoad::ConsoleForce));
