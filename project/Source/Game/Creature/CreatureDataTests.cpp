#include "CreatureData.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCreatureDefinitionValidTest, "Game.Creature.DefinitionValid", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCreatureDefinitionValidTest::RunTest(const FString& Parameters)
{
    const TCHAR* RequiredIds[] = {
        TEXT("BlightbloomDevourer"), TEXT("HedonisticSymbiote"), TEXT("Carniflora"),
        TEXT("OssuaryScorpion"), TEXT("Yearner"), TEXT("RunicPlagueCarrier"),
        TEXT("EchoOfTheSilentOne"), TEXT("GroveWarden"), TEXT("ChronovoreSandworm"),
        TEXT("GolemOfAForgottenAge"), TEXT("WanderingShard")
    };

    TSet<FName> RegisteredIds;
    for (const UCreatureDefinition* Definition : UCreatureDefinition::GetCanonicalDefinitions())
    {
        if (Definition)
        {
            TestFalse(TEXT("Canonical CreatureId must not be empty"), Definition->CreatureId.IsNone());
            if (!Definition->CreatureId.IsNone())
            {
                RegisteredIds.Add(Definition->CreatureId);
            }
        }
    }

    for (TObjectIterator<UCreatureDefinition> It; It; ++It)
    {
        const UCreatureDefinition* Definition = *It;
        if (!Definition || Definition->HasAnyFlags(RF_ClassDefaultObject))
        {
            continue;
        }
        TestFalse(TEXT("CreatureId must not be empty"), Definition->CreatureId.IsNone());
        if (!Definition->CreatureId.IsNone())
        {
            RegisteredIds.Add(Definition->CreatureId);
        }
    }

    for (const TCHAR* RequiredId : RequiredIds)
    {
        TestTrue(FString::Printf(TEXT("Definition exists: %s"), RequiredId), RegisteredIds.Contains(FName(RequiredId)));
    }
    return true;
}
#endif
