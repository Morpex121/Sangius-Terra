#include "CanonicalSpells.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneMatrix.h"
#include "Runes/FieldState.h"
#include "Runes/RunePhysicsTypes.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"

namespace
{
    FCanonicalSpell MakeSpell(FName Name, std::initializer_list<ERuneId> Runes, float Magnitude, float Cost)
    {
        FCanonicalSpell Spell;
        Spell.Name = Name;
        for (ERuneId Rune : Runes) Spell.Chain.Add(Rune);
        Spell.Magnitude = Magnitude;
        Spell.ResonanceCost = Cost;
        return Spell;
    }

    const TArray<FCanonicalSpell>& CanonicalRegistry()
    {
        static const TArray<FCanonicalSpell> Spells = {
            MakeSpell(TEXT("Dash"), {ERuneId::Raidho}, 1.0f, 20.0f),
            MakeSpell(TEXT("DoubleJump"), {ERuneId::Fehu, ERuneId::Raidho}, 1.0f, 25.0f),
            MakeSpell(TEXT("Hover"), {ERuneId::Gebo}, 0.5f, 15.0f),
            MakeSpell(TEXT("Teleport"), {ERuneId::Aether}, 1.0f, 40.0f),
            MakeSpell(TEXT("HealPulse"), {ERuneId::Uruz}, 1.5f, 30.0f),
            MakeSpell(TEXT("Fireball"), {ERuneId::Fehu, ERuneId::Fehu}, 1.5f, 35.0f),
            MakeSpell(TEXT("IceArmor"), {ERuneId::Isa, ERuneId::Nauthiz}, 1.0f, 30.0f),
            MakeSpell(TEXT("Lightning"), {ERuneId::Ansuz, ERuneId::Fehu}, 1.5f, 40.0f)
        };
        return Spells;
    }
}

const TArray<FCanonicalSpell>& FCanonicalSpells::GetRegisteredSpells()
{
    return CanonicalRegistry();
}

const FCanonicalSpell* FCanonicalSpells::FindSpell(FName SpellName)
{
    return CanonicalRegistry().FindByPredicate([SpellName](const FCanonicalSpell& Spell)
    {
        return Spell.Name.IsEqual(SpellName, ENameCase::IgnoreCase);
    });
}

bool FCanonicalSpells::ApplyCanonicalSpell(AActor* Caster, FName SpellName)
{
    if (!IsValid(Caster)) return false;
    const FCanonicalSpell* Spell = FindSpell(SpellName);
    UResonanceComponent* Resonance = Caster->FindComponentByClass<UResonanceComponent>();
    if (!Spell || !Resonance) return false;

    TArray<FRune> Chain;
    Chain.Reserve(Spell->Chain.Num());
    for (ERuneId RuneId : Spell->Chain)
    {
        FRune Rune;
        Rune.Id = RuneId;
        Rune.Magnitude = Spell->Magnitude;
        Chain.Add(Rune);
    }
    if (!Resonance->TrySpend(Chain)) return false;

    FRuneChain RuneChain;
    RuneChain.Runes = Chain;
    FFieldState Initial;
    FEnvironmentState Environment;
    Environment.ApplyMaterialDefaults();
    (void)URuneMatrix::ApplyChain(RuneChain, Initial, Environment);
    return true;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "GameFramework/Actor.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMagicCanonicalSpellsTest, "Game.Magic.CanonicalSpells", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMagicCanonicalSpellsTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    TestEqual(TEXT("Eight canonical spells are registered"), FCanonicalSpells::GetRegisteredSpells().Num(), 8);
    for (const FCanonicalSpell& Spell : FCanonicalSpells::GetRegisteredSpells())
    {
        TestTrue(*FString::Printf(TEXT("%s is registered"), *Spell.Name.ToString()), FCanonicalSpells::FindSpell(Spell.Name) != nullptr);
    }

    AActor* Caster = NewObject<AActor>();
    if (!TestNotNull(TEXT("Test caster created"), Caster)) return false;
    UResonanceComponent* Resonance = NewObject<UResonanceComponent>(Caster);
    Caster->AddInstanceComponent(Resonance);
    Resonance->DebugSetStateForTesting(100.0f, 0.0f);
    TestTrue(TEXT("Dash spell applies"), FCanonicalSpells::ApplyCanonicalSpell(Caster, TEXT("Dash")));
    TestTrue(TEXT("Dash called resonance spend (channel decreased)"), Resonance->GetCurrentChannel() < 100.0f);
    return true;
}
#endif
