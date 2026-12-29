#include "World/GameTimeSubsystem.h"

#include "Engine/World.h"
#include "TimerManager.h"
#include "World/TerraSystemsSave.h"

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

bool UGameTimeSubsystem::ValidCalendar(const UTerraSystemsSave& In)
{
    return !In.HasCalendar || (In.CalendarSeconds>=0. && FMath::IsFinite(In.CalendarSeconds) &&
        In.CalendarDayLength>=1.f && FMath::IsFinite(In.CalendarDayLength) && In.CalendarHours>0 &&
        In.CalendarSeconds/In.CalendarDayLength<MAX_int32-1. &&
        In.CalendarNextTick>=0.f && In.CalendarNextTick<=GameTimeTickIntervalSeconds);
}

bool UGameTimeSubsystem::CaptureCalendar(UTerraSystemsSave& Out) const
{
    if(!GetWorld()) return false;
    Out.HasCalendar=true;
    Out.CalendarSeconds=GameTimeSeconds;
    Out.CalendarDayLength=DayLengthSeconds;
    Out.CalendarHours=HoursPerDay;
    Out.CalendarNextTick=GetWorld()->GetTimerManager().GetTimerRemaining(GameTimeTickHandle);
    return ValidCalendar(Out);
}

bool UGameTimeSubsystem::RestoreCalendar(const UTerraSystemsSave& In)
{
    if(!In.HasCalendar) return true;
    if(!GetWorld() || !ValidCalendar(In)) return false;
    // Loading a day is not an elapsed-day event. Do not replay daily side effects.
    GameTimeSeconds=In.CalendarSeconds;
    DayLengthSeconds=In.CalendarDayLength;
    HoursPerDay=In.CalendarHours;
    DayIndex=int32(FMath::FloorToDouble(GameTimeSeconds/DayLengthSeconds));
    GetWorld()->GetTimerManager().SetTimer(GameTimeTickHandle,this,&UGameTimeSubsystem::HandleGameTimeTick,
        GameTimeTickIntervalSeconds,true,In.CalendarNextTick);
    return true;
}

void UGameTimeSubsystem::HandleGameTimeTick()
{
    AdvanceGameTime(GameTimeTickIntervalSeconds);
}
