#include "Materials/MaterialContactReactions.h"
#include "Materials/MaterialStateComponent.h"
#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/BoxComponent.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactOxidationTest, "Game.Materials.ContactOxidation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FContactOxidationTest::RunTest(const FString&)
{
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
    if (!TestNotNull(TEXT("Test world created"), World)) return false;

    AActor* IronActor = World->SpawnActor<AActor>();
    AActor* OxidiserActor = World->SpawnActor<AActor>();
    UBoxComponent* IronShape = NewObject<UBoxComponent>(IronActor);
    UBoxComponent* OxidiserShape = NewObject<UBoxComponent>(OxidiserActor);
    IronActor->SetRootComponent(IronShape);
    OxidiserActor->SetRootComponent(OxidiserShape);
    IronShape->RegisterComponent();
    OxidiserShape->RegisterComponent();
    OxidiserActor->SetActorLocation(FVector(100.f, 0.f, 0.f));

    UMaterialStateComponent* Iron = NewObject<UMaterialStateComponent>(IronActor);
    UMaterialStateComponent* Oxidiser = NewObject<UMaterialStateComponent>(OxidiserActor);
    IronActor->AddInstanceComponent(Iron);
    OxidiserActor->AddInstanceComponent(Oxidiser);
    Iron->RegisterComponent();
    Oxidiser->RegisterComponent();
    Iron->Profile = MakeIronProfile();
    Oxidiser->Profile = MakeAirProfile();
    Iron->Profile.Temperature_K = 700.f;

    UMaterialContactReactions* Reactions = NewObject<UMaterialContactReactions>(World);
    for (int32 Step = 0; Step < 120; ++Step) Reactions->ProcessContacts();
    TestTrue(TEXT("Iron oxidizes on contact"), Iron->Profile.OxidationLevel > 0.1f);
    World->DestroyWorld(false);
    return true;
}
#endif
