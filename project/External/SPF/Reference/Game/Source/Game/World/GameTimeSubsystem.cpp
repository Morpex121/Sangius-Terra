#include "World/GameTimeSubsystem.h"

#include "Engine/World.h"
#include "TimerManager.h"

// WD0 real->game conversion: 1 simulated real second = 1 game second, applied
// once per timer fire. File-prefixed name: unity blobs share one namespace
// (AGENTS.md §3, CANON §15.2).
static constexpr float GameTimeTickIntervalSeconds = 1.0f;

void UGameTimeSubsystem::OnWorldBeginPlay(UWorld& InWorld)
{
    Super::OnWorldBeginPlay(InWorld);
    // Timer-driven advance, not Tick (CANON §2). Same idiom as
    // UThermalPropagationSubsystem::OnWorldBeginPlay (ThermalPropagationSubsystem.cpp:285).
    InWorld.GetTimerManager().SetTimer(GameTimeTickHandle, this, &UGameTimeSubsystem::HandleGameTimeTick,
        GameTimeTickIntervalSeconds, true, GameTimeTickIntervalSeconds);
}

void UGameTimeSubsystem::Deinitialize()
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(GameTimeTickHandle);
    }
    Super::Deinitialize();
}

bool UGameTimeSubsystem::IsNight() const
{
    if (DayLengthSeconds <= 0.0f)
    {
        return false;
    }
    const double DayLength = static_cast<double>(DayLengthSeconds);
    const double Phase = FMath::Fmod(GameTimeSeconds, DayLength);
    return Phase >= DayLength * 0.5;
}

bool UGameTimeSubsystem::IsDay() const
{
    return !IsNight();
}

void UGameTimeSubsystem::AdvanceGameTime(float Seconds)
{
    if (Seconds <= 0.0f || DayLengthSeconds <= 0.0f)
    {
        return;
    }
    const double DayLength = static_cast<double>(DayLengthSeconds);
    const int32 OldDayIndex = static_cast<int32>(FMath::FloorToDouble(GameTimeSeconds / DayLength));
    GameTimeSeconds += static_cast<double>(Seconds);
    const int32 NewDayIndex = static_cast<int32>(FMath::FloorToDouble(GameTimeSeconds / DayLength));
    DayIndex = NewDayIndex;
    if (NewDayIndex != OldDayIndex)
    {
        OnDayChanged.Broadcast(NewDayIndex);
    }
}

void UGameTimeSubsystem::HandleGameTimeTick()
{
    AdvanceGameTime(GameTimeTickIntervalSeconds);
}
