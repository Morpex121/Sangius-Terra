#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Levels/TestRoomGameMode.h"
#include "NPC/BasicNPC.h"
#include "Runes/PhysicsRoomGameMode.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectGlobals.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNPCStubTest,"Game.Levels.NPCStub",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FNPCStubTest::RunTest(const FString& Parameters)
{
 (void)Parameters;
 const UWorld::InitializationValues Init=UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
 UWorld* World=UWorld::CreateWorld(EWorldType::Game,false,
  MakeUniqueObjectName(GetTransientPackage(),UWorld::StaticClass(),TEXT("NPCStubWorld")),
  GetTransientPackage(),true,ERHIFeatureLevel::Num,&Init);
 if(!TestNotNull(TEXT("NPC world"),World)) return false;
 TStrongObjectPtr<UWorld> KeepWorld(World);
 ATestRoomGameMode* Mode=World->SpawnActor<ATestRoomGameMode>();
 ATestRoomPlayerCharacter* Player=World->SpawnActor<ATestRoomPlayerCharacter>(FVector(800,0,100),FRotator::ZeroRotator);
 if(!TestNotNull(TEXT("game mode"),Mode)||!TestNotNull(TEXT("player"),Player)){World->DestroyWorld(false);return false;}
 Mode->SpawnTestRoomActors();
 ABasicNPC* NPC=Mode->GetSpawnedNPC();
 if(!TestNotNull(TEXT("NPC spawned by test room"),NPC)){World->DestroyWorld(false);return false;}
 TestEqual(TEXT("interaction distance"),NPC->InteractionDistance,200.0f);
 TestTrue(TEXT("player within 200 uu"),FVector::Dist(Player->GetActorLocation(),NPC->GetActorLocation())<=200.0f);
 APhysicsRoomPlayerController* PC=World->SpawnActor<APhysicsRoomPlayerController>();
 Player->SetActorLocation(NPC->GetActorLocation()+FVector(100,0,0));
 if (PC) PC->Possess(Player);
 if(!TestNotNull(TEXT("player controller"),PC)){World->DestroyWorld(false);return false;}
 PC->Possess(Player);
 NPC->Interact(PC);
 TestEqual(TEXT("interaction line shown"),NPC->GetLastInteractionText().ToString(),FString(TEXT("Hello there.")));
 World->DestroyWorld(false);
 return true;
}
#endif
