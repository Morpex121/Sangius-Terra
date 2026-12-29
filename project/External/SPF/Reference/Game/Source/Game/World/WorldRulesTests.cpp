#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "World/WorldRulesData.h"
#include "Runes/RuneCastSpeed.h"

#if WITH_DEV_AUTOMATION_TESTS

// 0B: world rules have one home (UWorldRulesData / WorldRules). The asset CDO
// and the consumers must agree with the single source; derived values (game
// hour) are computed, never stored as a second input.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldRulesSingleSource, "Game.World.Rules.SingleSource",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FWorldRulesSingleSource::RunTest(const FString&)
{
	const UWorldRulesData* Rules = GetDefault<UWorldRulesData>();
	if (!TestNotNull(TEXT("world rules CDO"), Rules))
	{
		return false;
	}
	TestEqual(TEXT("cast unlock"), Rules->CastUnlockResonance, WorldRules::CastUnlockResonance);
	TestEqual(TEXT("ritual unlock"), Rules->RitualUnlockResonance, WorldRules::RitualUnlockResonance);
	TestEqual(TEXT("long chain"), Rules->LongChainResonance, WorldRules::LongChainResonance);
	TestEqual(TEXT("impulse void"), Rules->ImpulseVoidPerRune, WorldRules::ImpulseVoidPerRune);
	TestEqual(TEXT("cast void"), Rules->CastVoidPerRune, WorldRules::CastVoidPerRune);
	TestEqual(TEXT("ritual void"), Rules->RitualVoidPerRune, WorldRules::RitualVoidPerRune);
	TestEqual(TEXT("refund"), Rules->RitualRefundFraction, WorldRules::RitualRefundFraction);
	TestEqual(TEXT("day seconds"), Rules->DayLengthSeconds, WorldRules::DayLengthSeconds);
	TestEqual(TEXT("hours per day"), Rules->HoursPerDay, WorldRules::HoursPerDay);
	TestEqual(TEXT("body budget"), Rules->ActiveBodyBudget, WorldRules::ActiveBodyBudget);
	TestEqual(TEXT("fragment cap"), Rules->FragmentCap, WorldRules::FragmentCap);

	TestEqual(TEXT("cast speed threshold delegates"), RuneCastSpeed::CastUnlockResonance, WorldRules::CastUnlockResonance);
	TestEqual(TEXT("ritual void delegates"), RuneCastSpeed::RitualVoidPerRune, WorldRules::RitualVoidPerRune);

	const double HourSeconds = double(Rules->DayLengthSeconds) / double(Rules->HoursPerDay);
	TestTrue(TEXT("game hour derived = 3600 s (LOG-45 1:1)"), FMath::Abs(HourSeconds - 3600.0) < 1.e-3);
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS