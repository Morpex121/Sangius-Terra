// CR4 gate Game.Creature.DevourerFight: the Blightbloom Devourer fights by
// canon (BESTIARY-CANON.md 2.1, CANON.md 9): stationary, drains every living
// actor in its radius and heals itself, fire nearly useless / cold works /
// Life feeds it, and its death salts the earth (CR3 integration).

#include "CreatureFightTestFixtures.h"

#include "DevourerBehaviorComponent.h"
#include "EcologicalEffectSubsystem.h"
#include "Materials/MaterialStateComponent.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

static AActor* DevourerFightSpawnSoil(UWorld* World, const FVector& Location)
{
    AActor* Soil = World->SpawnActor<AActor>(Location, FRotator::ZeroRotator);
    CreatureFightFixture::AnchorLocation(Soil, Location);
    UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Soil);
    Material->Profile.MaterialName = TEXT("Soil");
    Soil->AddInstanceComponent(Material);
    Material->RegisterComponent();
    return Soil;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(
    FCreatureDevourerFightTest,
    "Game.Creature.DevourerFight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCreatureDevourerFightTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    CreatureFightFixture::FWorld Fixture(TEXT("DevourerFightWorld"));
    UWorld* World = Fixture.Get();
    if (!TestNotNull(TEXT("Devourer fight world created"), World))
    {
        return false;
    }

    UCreatureDefinition* Definition = CreatureFightFixture::FindDefinition(TEXT("BlightbloomDevourer"));
    if (!TestNotNull(TEXT("Canonical BlightbloomDevourer definition exists"), Definition))
    {
        return false;
    }
    TestEqual(TEXT("Devourer origin is Distorted"), static_cast<int32>(Definition->Origin), static_cast<int32>(ECreatureOrigin::Distorted));
    TestTrue(TEXT("Devourer is an ecological keystone"), Definition->bEcologicalKeystone);
    const float FireResist = Definition->Resistance.FindRef(EElement::Fire);
    const float IceResist = Definition->Resistance.FindRef(EElement::Ice);
    const float LifeResist = Definition->Resistance.FindRef(EElement::Life);
    TestTrue(TEXT("Fire is nearly useless against the charred shell"), FireResist >= 0.0f && FireResist < 0.5f);
    TestTrue(TEXT("Cold works better than neutral"), IceResist > 1.0f);
    TestTrue(TEXT("Life school feeds the distorted creature"), LifeResist < 0.0f);

    UHealthComponent* DevourerHealth = nullptr;
    AActor* Devourer = CreatureFightFixture::SpawnWithHealth(World, FVector::ZeroVector, 500.0f, DevourerHealth);
    if (!TestNotNull(TEXT("Devourer spawned"), Devourer))
    {
        return false;
    }
    UDevourerBehaviorComponent* Behavior = CreatureFightFixture::AddComponent<UDevourerBehaviorComponent>(
        Devourer, [Definition](UDevourerBehaviorComponent* C) { C->Definition = Definition; C->bAutoStart = false; });
    CreatureFightFixture::AddComponent<UEcologicalDeathComponent>(
        Devourer, [Definition](UEcologicalDeathComponent* C) { C->Definition = Definition; });

    UHealthComponent* FarHealth = nullptr;
    AActor* Far = CreatureFightFixture::SpawnWithHealth(World, FVector(3000.0f, 0.0f, 0.0f), 100.0f, FarHealth);
    AActor* InsideSoil = DevourerFightSpawnSoil(World, FVector(1000.0f, 0.0f, 0.0f));
    AActor* OutsideSoil = DevourerFightSpawnSoil(World, FVector(3000.0f, 1000.0f, 0.0f));
    if (!TestNotNull(TEXT("Far prey spawned"), Far) || !TestNotNull(TEXT("Inside soil spawned"), InsideSoil) ||
        !TestNotNull(TEXT("Outside soil spawned"), OutsideSoil))
    {
        return false;
    }

    // Stationary: even with an explicit target far outside the drain radius it never moves and never chases.
    Behavior->SetTarget(Far);
    const FVector StartLocation = Devourer->GetActorLocation();
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Devourer stays stationary"), Devourer->GetActorLocation(), StartLocation);
    TestEqual(TEXT("Prey outside the drain radius is untouched"), FarHealth->GetHealth(), 100.0f);

    // Living prey inside the radius (spawned after the stationary check so the
    // first feeding step below is the first drain they ever see).
    UHealthComponent* NearHealthA = nullptr;
    AActor* NearA = CreatureFightFixture::SpawnWithHealth(World, FVector(300.0f, 0.0f, 0.0f), 100.0f, NearHealthA);
    UHealthComponent* NearHealthB = nullptr;
    AActor* NearB = CreatureFightFixture::SpawnWithHealth(World, FVector(0.0f, 400.0f, 0.0f), 100.0f, NearHealthB);
    if (!TestNotNull(TEXT("Near prey A spawned"), NearA) || !TestNotNull(TEXT("Near prey B spawned"), NearB))
    {
        return false;
    }

    // Pre-damage the Devourer so feeding is visible as self-healing.
    DevourerHealth->ApplyDamage(100.0f);
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Living prey inside the radius is drained (10 HP/s)"), NearHealthA->GetHealth(), 90.0f);
    TestEqual(TEXT("Every living actor in the radius is fed on"), NearHealthB->GetHealth(), 90.0f);
    TestEqual(TEXT("Devourer heals with the stolen life"), DevourerHealth->GetHealth(), 420.0f);
    TestEqual(TEXT("Devourer is feeding"), static_cast<int32>(Behavior->GetDevourerState()), static_cast<int32>(EDevourerBehaviorState::Feeding));

    // Corpses are not food.
    NearHealthB->ApplyDamage(100.0f);
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("Dead prey stays dead and is not drained"), NearHealthB->GetHealth(), 0.0f);
    TestEqual(TEXT("Only the living prey feeds the Devourer"), DevourerHealth->GetHealth(), 430.0f);
    TestEqual(TEXT("Living prey keeps being drained"), NearHealthA->GetHealth(), 80.0f);

    // Elemental routing through the canonical resistance profile.
    const float BeforeFire = DevourerHealth->GetHealth();
    UCreatureCombatLibrary::ApplyElementalDamage(DevourerHealth, Definition, 100.0f, EElement::Fire);
    TestEqual(TEXT("Fire damage is reduced to the charred-shell multiplier"), DevourerHealth->GetHealth(), BeforeFire - 100.0f * FireResist, 0.01f);
    const float BeforeIce = DevourerHealth->GetHealth();
    UCreatureCombatLibrary::ApplyElementalDamage(DevourerHealth, Definition, 100.0f, EElement::Ice);
    TestEqual(TEXT("Cold damage is amplified"), DevourerHealth->GetHealth(), BeforeIce - 100.0f * IceResist, 0.01f);
    const float BeforeLife = DevourerHealth->GetHealth();
    UCreatureCombatLibrary::ApplyElementalDamage(DevourerHealth, Definition, 100.0f, EElement::Life);
    TestEqual(TEXT("Life magic feeds instead of hurting"), DevourerHealth->GetHealth(), BeforeLife + 100.0f * -LifeResist, 0.01f);

    // Killing it is mercy to the land: death salts the soil within 20 m (CR3 integration).
    UCreatureCombatLibrary::ApplyElementalDamage(DevourerHealth, Definition, 10000.0f, EElement::Ice);
    TestTrue(TEXT("Devourer dies to cold"), DevourerHealth->IsDead());
    TestEqual(TEXT("Soil within 20 m of the corpse becomes salt"),
        InsideSoil->FindComponentByClass<UMaterialStateComponent>()->Profile.MaterialName, FName(TEXT("SaltPanSoil")));
    TestEqual(TEXT("Soil outside 20 m stays soil"),
        OutsideSoil->FindComponentByClass<UMaterialStateComponent>()->Profile.MaterialName, FName(TEXT("Soil")));

    // Death ends the feeding.
    const float PreyAfterDeath = NearHealthA->GetHealth();
    Behavior->UpdateBehavior(1.0f);
    TestEqual(TEXT("A dead Devourer drains nothing"), NearHealthA->GetHealth(), PreyAfterDeath);
    return true;
}

#endif
