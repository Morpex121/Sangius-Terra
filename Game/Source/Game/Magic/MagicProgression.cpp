#include "MagicProgression.h"

UMagicProgression::UMagicProgression()
{
    PrimaryComponentTick.bCanEverTick = false;
    KnownRunes.Add(ERuneId::Fehu);
    KnownRunes.Add(ERuneId::Isa);
    KnownRunes.Add(ERuneId::Raidho);
}

float UMagicProgression::GetDiscoveryProgress(ERuneId Rune) const
{
    return DiscoveryProgress.FindRef(Rune);
}

void UMagicProgression::OnRuneCast(ERuneId Rune)
{
    if (KnownRunes.Contains(Rune))
    {
        return;
    }

    float& Progress = DiscoveryProgress.FindOrAdd(Rune);
    Progress = FMath::Min(1.0f, Progress + 0.1f);
    if (Progress >= 1.0f)
    {
        KnownRunes.Add(Rune);
    }
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMagicProgressionTest, "Game.Magic.Progression", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMagicProgressionTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    UMagicProgression* Progression = NewObject<UMagicProgression>();
    const ERuneId UnknownRune = ERuneId::Uruz;
    TestFalse(TEXT("Uruz begins undiscovered"), Progression->KnowsRune(UnknownRune));
    for (int32 Cast = 0; Cast < 10; ++Cast)
    {
        Progression->OnRuneCast(UnknownRune);
    }
    TestTrue(TEXT("Ten casts discover Uruz"), Progression->KnowsRune(UnknownRune));
    TestEqual(TEXT("Discovery reaches one"), Progression->GetDiscoveryProgress(UnknownRune), 1.0f);
    TestEqual(TEXT("Magic level includes the newly known rune"), Progression->GetMagicLevel(), 4);
    return true;
}
#endif
