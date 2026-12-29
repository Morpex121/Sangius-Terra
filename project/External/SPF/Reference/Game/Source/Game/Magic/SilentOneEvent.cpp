#include "SilentOneEvent.h"
#include "Runes/ResonanceComponent.h"

USilentOneEvent::USilentOneEvent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
}

void USilentOneEvent::BeginPlay()
{
    Super::BeginPlay();
    Resonance = GetOwner() ? GetOwner()->FindComponentByClass<UResonanceComponent>() : nullptr;
    // Poll until the first spend; Resonance has no notification for ordinary spends.
    SetComponentTickEnabled(Resonance != nullptr);
}

void USilentOneEvent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
    Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
    if (!Resonance)
    {
        SetComponentTickEnabled(false);
        return;
    }

    const float VoidEnergy = Resonance->GetVoidEnergy();
    SetComponentTickEnabled(VoidEnergy > 0.0f);
    UpdateActiveState(VoidEnergy);
}

void USilentOneEvent::UpdateActiveState(float VoidEnergy)
{
    if (VoidEnergy > 5.0f)
    {
        if (!bSilentOneActive)
        {
            bSilentOneActive = true;
            OnSilentOneArrived.Broadcast();
#if WITH_DEV_AUTOMATION_TESTS
            ++TestArrivalCount;
#endif
        }
    }
    else if (bSilentOneActive)
    {
        bSilentOneActive = false;
        OnSilentOneDeparted.Broadcast();
#if WITH_DEV_AUTOMATION_TESTS
        ++TestDepartureCount;
#endif
    }
}

#if WITH_DEV_AUTOMATION_TESTS
void USilentOneEvent::DebugEvaluateVoidEnergyForTesting(float VoidEnergy)
{
    UpdateActiveState(VoidEnergy);
}

#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMagicSilentOneTest, "Game.Magic.SilentOne", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMagicSilentOneTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    USilentOneEvent* Event = NewObject<USilentOneEvent>();
    Event->DebugEvaluateVoidEnergyForTesting(5.1f);
    TestTrue(TEXT("Void energy 5.1 activates the Silent One"), Event->IsSilentOneActive());
    TestEqual(TEXT("Arrival fires once"), Event->GetArrivalCountForTesting(), 1);

    Event->DebugEvaluateVoidEnergyForTesting(4.9f);
    TestFalse(TEXT("Void energy 4.9 clears the Silent One"), Event->IsSilentOneActive());
    TestEqual(TEXT("Departure fires once"), Event->GetDepartureCountForTesting(), 1);
    return true;
}
#endif
