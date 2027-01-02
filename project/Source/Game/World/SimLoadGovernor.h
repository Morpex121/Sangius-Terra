// SIM-LOAD-C (C2): budget governor (docs/SIM-LOAD-ADDENDUM.md, section C).
// Overload SIMPLIFIES the representation, it never disables physics: water grain
// caps are lowered through the facade's PUBLIC API (SphCore().Params + EnforceCaps,
// which merges and keeps the ledger), new splash requests follow the level cap.
// Ladder: 0 original caps -> 1 half caps -> 2 quarter caps + VfxCapScale 0.5 ->
// 3 flag OverloadUnresolved + owner Warning once per 5 s.
// Time is MODEL time: Tick feeds a real wall-clock delta (FPlatformTime::Seconds;
// the engine clamps FApp::GetDeltaTime at 125 ms and hides 3 fps frames), tests
// feed virtual frames through FeedFrameMs. The p95 window is TIME based: the last
// WindowSeconds of frames, never fewer than MinWindowFrames samples. Rise needs
// WindowsToRise consecutive overloaded evaluations, fall needs CalmHoldSeconds of
// continuous calm (p95 < CalmP95Ms); any two transitions are at least
// MinSecondsBetweenTransitions apart.
// Triggers (any): window p95 > FrameBudgetMs, active SPH grains above 90% of the
// DATA cap, water VFX pool filled, or the body metric above WorldRules::
// ActiveBodyBudget. The body metric is max(URuneActiveBodyBudget count, raw world
// census of primitives with IsSimulatingPhysics()) - the budget counter alone is
// blind to raw StaticMeshActor Chaos bodies.
// Census: one pass walks actors and examines at most MaxCensusComponentsPerCall
// primitive components, resuming on the next call (a truncated call bumps the
// truncation counter); the body count updates when a pass completes.
// Previously granted effects drain normally. Overload uses the original pool size.
// Unity discipline: SimLoad prefix, qualified types, no file-scope using.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "Stats/Stats.h"
#include "SimLoadGovernor.generated.h"

class AActor;

UCLASS()
class GAME_API USimLoadGovernorSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	// --- Thresholds: named constants, no magic numbers in the logic. Frame budget
	// target is 33.3 ms on the RTX 3060 Laptop; tests feed virtual frames only.
	static constexpr float FrameBudgetMs = 33.3f;
	static constexpr float CalmP95Ms = 28.f;
	static constexpr float WindowSeconds = 2.f;
	static constexpr int32 MinWindowFrames = 8;
	static constexpr int32 MaxWindowSamples = 2048;
	static constexpr float EvalIntervalSeconds = 0.25f;
	static constexpr int32 WindowsToRise = 2;
	static constexpr float CalmHoldSeconds = 8.f;
	static constexpr float MinSecondsBetweenTransitions = 3.f;
	static constexpr int32 MaxLevel = 3;
	static constexpr float GrainPressureFraction = 0.9f;
	static constexpr float CapScaleLevel1 = 0.5f;
	static constexpr float CapScaleLevel2 = 0.25f;
	static constexpr float VfxCapScaleLevel2 = 0.5f;
	static constexpr float UnresolvedWarnPeriodSeconds = 5.f;
	static constexpr float CensusPeriodSeconds = 0.5f;
	static constexpr int32 MaxCensusComponentsPerCall = 2000;

	// ~UTickableWorldSubsystem
	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// Wall time drives census, window age and hysteresis. Only intentional
	// engine pacing is discounted from cost. Virtual frames assume zero wait.
	void FeedFrameMs(float FrameMs);
	void FeedTimedFrameMs(float WallMs, float IdleMs, float OvershootMs);

	// Console/debug override: 0..MaxLevel pins the level, -1 releases to automatic.
	void SetForcedLevel(int32 InLevel);

	// --- Read-only API (console / BP / Python) ---
	UFUNCTION(BlueprintCallable, Category = "SimLoad")
	int32 GetLevel() const { return Level; }

	UFUNCTION(BlueprintCallable, Category = "SimLoad")
	float GetP95Ms() const { return LastP95Ms; }

	UFUNCTION(BlueprintCallable, Category = "SimLoad")
	int32 GetCensusCount() const { return CensusBodies; }

    // Only optional chips consume this allowance. The two sides are mandatory.
    int32 AvailableCutChips() const;
    static int32 LiquidStepBudget(int32 Load,double DebtS,double FrameS,bool AgeDebt);

	UFUNCTION(BlueprintCallable, Category = "SimLoad")
	int32 GetCensusTruncations() const { return CensusTruncations; }

	UFUNCTION(BlueprintCallable, Category = "SimLoad")
	int32 GetCensusExaminedLastCall() const { return LastCensusExamined; }

	// "level=N p95=.. bodies=.. grains=.. vfx=.. census=.. window_ms=.." plus caps.
	UFUNCTION(BlueprintCallable, Category = "SimLoad")
	FString GetStatsString() const;

	UFUNCTION(BlueprintCallable, Category = "SimLoad")
	int32 GetTransitionCount() const { return TransitionCount; }

private:
	void PushSample(float FrameMs);
	float ComputeWindowP95Ms(int32& OutSampleCount, float& OutWindowMs) const;
	void EvaluateWindow(float EvalDt);
	void RunCensusStep();
	void TransitionTo(int32 NewLevel);
	void ApplyCapsForLevel(int32 InLevel);
	bool IsOverloaded() const;
	int32 GetActiveBodyCount() const;
	void WarnUnresolved();

	int32 Level = 0;
	int32 TransitionCount = 0;
	float LastP95Ms = 0.f;
	float LastWallMs = 0.f;
	float LastPacingMs = 0.f;
	float LastWindowMs = 0.f;
	float ElapsedSec = 0.f;
	float LastTransitionSec = 0.f;
	float LastEvalSec = 0.f;
	float LastCensusSec = 0.f;
	float LastUnresolvedWarnSec = -1e9f;
	double LastTickRealSec = -1.0;

	// Ring of frame samples inside the time window (p95 source).
	TArray<float> SampleMs;
	TArray<float> SampleTimeSec;
	int32 SampleHead = 0;
	int32 SampleCount = 0;

	int32 RiseWindows = 0;
	float CalmSeconds = 0.f;

	// Body census (raw world primitives with IsSimulatingPhysics()).
	bool bCensusPassActive = false;
	TArray<TWeakObjectPtr<AActor>> CensusActors;
	int32 CensusCursor = 0;
	int32 CensusCompCursor = 0;
	int32 CensusAccum = 0;
	int32 CensusBodies = 0;
	int32 CensusTruncations = 0;
	int32 LastCensusExamined = 0;

	// Caps saved once before the first simplification; restored EXACTLY at level 0.
	bool bBaselineCaptured = false;
	int32 BaselineCapLocal = 0;
	int32 BaselineCapGlobal = 0;
	bool bCapsDirty = false;
	float VfxCapScale = 1.f;
	bool bOverloadUnresolved = false;

	bool bForced = false;
	int32 ForcedLevel = 0;
};
