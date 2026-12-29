#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "World/WorldRulesData.h"
#include "GameTimeSubsystem.generated.h"

// WD0: canonical game clock. Non-dynamic multicast follows the proven CS3
// pattern (CastPresentationComponent.h:19) so tests can bind lambdas without
// a UFUNCTION listener UObject inside a WITH_DEV_AUTOMATION_TESTS guard.
DECLARE_MULTICAST_DELEGATE_OneParam(FGameDayChanged, int32 /*NewDayIndex*/);

// Game time for the world: AI2 schedules, WD3 Forgetfulness (N game days) and
// the honest DaylightOnly drop constraint all read this clock instead of wall
// time. World-level subsystem: every transient test world gets its own clock,
// and UWorld::BeginPlay dispatches OnWorldBeginPlay without a GameMode
// (World.cpp:6166). Production advance is a 1 s FTimerManager repeat, never a
// per-frame Tick (CANON §2).
UCLASS()
class GAME_API UGameTimeSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void OnWorldBeginPlay(UWorld& InWorld) override;
    virtual void Deinitialize() override;

    // Day length and hours come from UWorldRulesData (CANON §11 / LOG-45:
    // 24 game hours, 86400 real seconds per day, 1:1). Night is the second half.
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|Time", meta = (ClampMin = "1.0"))
    float DayLengthSeconds = WorldRules::DayLengthSeconds;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "World|Time", meta = (ClampMin = "1"))
    int32 HoursPerDay = WorldRules::HoursPerDay;

    // Monotonic game seconds since world start. Double so day arithmetic stays
    // exact far beyond the float ULP horizon.
    UPROPERTY(BlueprintReadOnly, Category = "World|Time")
    double GameTimeSeconds = 0.0;

    // Floor(GameTimeSeconds / DayLengthSeconds); refreshed on every advance.
    UPROPERTY(BlueprintReadOnly, Category = "World|Time")
    int32 DayIndex = 0;

    UFUNCTION(BlueprintPure, Category = "World|Time")
    bool IsNight() const;

    UFUNCTION(BlueprintPure, Category = "World|Time")
    bool IsDay() const;

    // Test/debug advance. Non-positive steps are ignored. Crossing one or more
    // day boundaries broadcasts OnDayChanged once, with the final day index.
    UFUNCTION(BlueprintCallable, Category = "World|Time")
    void AdvanceGameTime(float Seconds);

    FGameDayChanged OnDayChanged;

    bool CaptureCalendar(class UTerraSystemsSave& Out) const;
    static bool ValidCalendar(const class UTerraSystemsSave& In);
    bool RestoreCalendar(const class UTerraSystemsSave& In);

private:
    void HandleGameTimeTick();

    FTimerHandle GameTimeTickHandle;
};
