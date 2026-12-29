// H2: Stellar reachability calibration (PLAY1 п.10/11).
// Owner goal: star in 3-4 Gebo×5 rituals, black hole in 6-8 at resonance 400+.
// Gebo×5 ritual = chainLength×3 = 15 casts/ritual (NotifyGeboRitual).
// amp = (1+Casts*CastGain)*(1+Resonance*ResonanceGain)*(log10(Mass+1)+1), CastGain=0.25.
// Feed = 2 granite blocks 1m³ = 5400 kg (rho 2700). Phase transitions themselves
// are proven by Game.Runes.Physics.StellarFullPath (S5); these gates prove the
// amplification crosses the phase thresholds at the intended ritual counts.
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "RunePhysicsComponent.h"
#include "../Physics/StellarPhysics.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace StellarH2Reach
{
	constexpr float Resonance = 400.f;
	constexpr float FeedMassKg = 5400.f;   // 2 × 1m³ granite (rho 2700)
	constexpr int32 CastsPerRitual = 5 * 3; // Gebo×5 = chainLength×3
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneStellarStarReachableTest, "Game.Runes.Physics.StarReachable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneStellarStarReachableTest::RunTest(const FString&)
{
	using namespace StellarH2Reach;
	using namespace StellarThresholds;
	// 3-4 rituals -> Star amplification (> Stellar_Gravity, still < BH_Gravity).
	const float Amp3 = ComputeGravityAmplification(3 * CastsPerRitual, Resonance, FeedMassKg);
	const float Amp4 = ComputeGravityAmplification(4 * CastsPerRitual, Resonance, FeedMassKg);
	TestTrue(TEXT("star reachable at 3 rituals (amp>Stellar_Gravity)"), Amp3 > Stellar_Gravity);
	TestTrue(TEXT("star reachable at 4 rituals (amp>Stellar_Gravity)"), Amp4 > Stellar_Gravity);
	TestTrue(TEXT("4 rituals still below black-hole collapse"), Amp4 < BH_Gravity);
	TestTrue(TEXT("feed mass exceeds protostar mass"), FeedMassKg > Protostar_MassKg);
	// Gebo×5 ritual counts as chainLength×3 casts.
	URunePhysicsComponent* Comp = NewObject<URunePhysicsComponent>(GetTransientPackage());
	if (!TestNotNull(TEXT("transient stellar component"), Comp)) return false;
	Comp->NotifyGeboRitual(5);
	TestEqual(TEXT("Gebo x5 ritual = 15 casts"), Comp->GetStellarState().GeboCastCount, CastsPerRitual);
	Comp->NotifyGeboRitual(5);
	TestEqual(TEXT("two rituals = 30 casts"), Comp->GetStellarState().GeboCastCount, 2 * CastsPerRitual);
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneStellarBlackHoleReachableTest, "Game.Runes.Physics.BlackHoleReachable",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneStellarBlackHoleReachableTest::RunTest(const FString&)
{
	using namespace StellarH2Reach;
	using namespace StellarThresholds;
	// 6-8 rituals at resonance 400+ -> black-hole amplification (> BH_Gravity).
	const float Amp6 = ComputeGravityAmplification(6 * CastsPerRitual, Resonance, FeedMassKg);
	const float Amp8 = ComputeGravityAmplification(8 * CastsPerRitual, Resonance, FeedMassKg);
	TestTrue(TEXT("black hole reachable at 6 rituals (amp>BH_Gravity)"), Amp6 > BH_Gravity);
	TestTrue(TEXT("black hole reachable at 8 rituals (amp>BH_Gravity)"), Amp8 > BH_Gravity);
	TestTrue(TEXT("feed mass exceeds black-hole mass threshold"), FeedMassKg > BH_MassKg);
	// Below 6 rituals not yet collapsed (calibration window).
	const float Amp4 = ComputeGravityAmplification(4 * CastsPerRitual, Resonance, FeedMassKg);
	TestTrue(TEXT("4 rituals not yet black hole"), Amp4 < BH_Gravity);
	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
