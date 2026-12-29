#include "Misc/AutomationTest.h"
#include "ResonanceComponent.h"
#include "RuneCasterComponent.h"
#include "RuneLoadoutComponent.h"
#include "RunePhysicsTestRoom.h"
#include "RunePhysicsTestItem.h"
#include "RuneRoomPayerTestListener.h"
#include "RuneMatrix.h"
#include "Engine/World.h"
#include "RHI.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Components/SceneComponent.h"
#include "UObject/UObjectGlobals.h"

// Values updated to non-depleting resonance counter per owner decision 2026-11-23
// (изменён под решение владельца); transaction structure/intent preserved.
#if WITH_DEV_AUTOMATION_TESTS
// Private test adapter may inspect sealed receipts; no shipping/public injection API.
struct FRuneRoomPayerTestAccess
{
 static ARunePhysicsTestItem* CreateWater(ARunePhysicsTestRoom& Room)
 { return Room.CreateItem(TEXT("payer-water"),EMaterialType::Water,.01,.1,FVector(5,0,0)); }
 static uint64 SeedReservation(URuneCasterComponent& C,ARunePhysicsTestRoom& Room,ARunePhysicsTestItem& Item,const TArray<FRune>& Chain)
 {
  uint64 Enrollment=0;
  if(!C.IsRoomCasterAuthorityActive() || !Room.GetCastOwnerGeneration(Item,Enrollment)) return 0;
  C.ReservedRoom=&Room; C.ReservedItem=&Item; C.ReservedEnrollment=Enrollment;
  C.ReservedGeneration=Item.RoomSourceGeneration; C.ReservedCasterEpoch=C.RoomCasterEpoch;
  C.ReservedLoadout=C.Loadout; C.ReservedLoadoutEpoch=C.Loadout->RoomLoadoutEpoch;
  C.ReservedChainRevision=C.Loadout->RoomChainRevision;
  C.ReservedChain=Chain; C.RoomReservationId=++C.NextRoomReservationId;
  // The adapter seeds only the native reservation path, never marks an effect paid.
  // Actual cursor-positive coverage is independently required below.
  C.ReservedPayer=C.GetOwner()->FindComponentByClass<UResonanceComponent>();
  return C.RoomReservationId;
 }
 static bool Prepare(UResonanceComponent& P,uint64 Id) { UResonanceComponent::FRoomPreparedDebit D; return P.PrepareRoomDebit(Id,D); }
 static bool Commit(UResonanceComponent& P,uint64 Id)
 { UResonanceComponent::FRoomPreparedDebit D; if(!P.PrepareRoomDebit(Id,D)) return false; P.CommitRoomDebitNoNotify(D); return true; }
 static bool HasNotification(UResonanceComponent& P,uint64 Id)
 { UResonanceComponent::FRoomNotification N; return P.TakeRoomNotification(Id,N); }
 static void CancelCaster(URuneCasterComponent& C) { C.CancelRoomReservation(C.RoomReservationId); }
 static float Held(const UResonanceComponent& P) { return P.HeldRoomRaw(); }
 static uint64 Reserve(UResonanceComponent& P,URuneCasterComponent& C,const TArray<FRune>& Chain)
 { const uint64 Id=P.ReserveRoomSpend(C,Chain); C.PayerDebitId=Id; return Id; }
 static void Cancel(UResonanceComponent& P,uint64 Id) { P.CancelRoomSpend(Id); }
 static bool HasReservation(const URuneCasterComponent& C) { return C.RoomReservationId!=0; }
};
namespace
{
TArray<FRune> HeatChain()
{ FRune R; R.Id=ERuneId::Fehu; R.Magnitude=1; return {R}; }
struct FRoomPayerFixture
{
 UWorld* World=nullptr;
 APawn* Pawn=nullptr; APlayerController* PC=nullptr;
 URuneCasterComponent* Caster=nullptr; URuneLoadoutComponent* Loadout=nullptr;
 UResonanceComponent* Payer=nullptr; ARunePhysicsTestRoom* Room=nullptr; ARunePhysicsTestItem* Item=nullptr;
 bool Initialize()
 {
  const auto Initialization=UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false);
  World=UWorld::CreateWorld(EWorldType::Game,false,MakeUniqueObjectName(GetTransientPackage(),UWorld::StaticClass(),TEXT("RoomPayerFixture")),GetTransientPackage(),false,GMaxRHIFeatureLevel,&Initialization);
  if(!World) return false;
  Room=World->SpawnActor<ARunePhysicsTestRoom>(); Pawn=World->SpawnActor<APawn>(); PC=World->SpawnActor<APlayerController>();
  if(!Room || !Pawn || !PC) return false;
  auto* Root=NewObject<USceneComponent>(Pawn); Pawn->AddInstanceComponent(Root); Pawn->SetRootComponent(Root); Root->RegisterComponent();
  Loadout=NewObject<URuneLoadoutComponent>(Pawn); Pawn->AddInstanceComponent(Loadout); Loadout->RegisterComponent();
  Payer=NewObject<UResonanceComponent>(Pawn); Pawn->AddInstanceComponent(Payer); Payer->RegisterComponent();
  Caster=NewObject<URuneCasterComponent>(Pawn); Pawn->AddInstanceComponent(Caster); Caster->RegisterComponent();
  Pawn->DispatchBeginPlay(); PC->DispatchBeginPlay(); PC->Possess(Pawn);
  Item=FRuneRoomPayerTestAccess::CreateWater(*Room); if(!Item) return false;
  Room->bSourcesReady=true; Room->RecomputeLedger(); Room->Ledger.InitialJ=Room->Ledger.ThermalJ+Room->Ledger.KineticJ+Room->Ledger.PotentialJ;
  Item->AddPart(TEXT("/Engine/BasicShapes/Sphere.Sphere"),FVector::ZeroVector,FVector(.2));
  Pawn->SetActorLocation(FVector::ZeroVector); PC->SetControlRotation(FRotator::ZeroRotator); PC->SetViewTarget(Pawn);
  return true;
 }
 ~FRoomPayerFixture() { if(World) World->DestroyWorld(false); }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePayerGenericParity,"Game.Runes.Physics.FullRoom.F3c.Payer.GenericNoHoldParity",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRunePayerGenericParity::RunTest(const FString&)
{
 auto* P=NewObject<UResonanceComponent>(); const auto Chain=HeatChain();
 for(bool DB:{false,true}) for(float Channel:{0.f,20.f})
 {
  P->DebugSetStateForTesting(Channel,0,DB,0);
  TestTrue(TEXT("valid generic spend never refuses"),P->TrySpend(Chain));
  TestEqual(TEXT("canonical additive channel"),P->GetCurrentChannel(),Channel+Chain.Num());
  TestEqual(TEXT("available equals counter; Dragon Blood does not scale"),P->GetAvailableChannel(),Channel+Chain.Num());
  TestEqual(TEXT("practice grows by rune count"),P->GetPractice(),static_cast<float>(Chain.Num()));
  FResonanceOverloadRecord Record;
  TestFalse(TEXT("no overload record ever"),P->GetLastOverloadRecord(Record));
 }
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePayerEscrow,"Game.Runes.Physics.FullRoom.F3c.Payer.EscrowCompetingSpend",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRunePayerEscrow::RunTest(const FString&)
{
 FRoomPayerFixture F; if(!TestTrue(TEXT("real begunplay owned components"),F.Initialize())) return false;
 const auto Chain=HeatChain(); F.Loadout->DebugSetPendingChainForTesting(Chain); F.Payer->DebugSetStateForTesting(20,0);
 TestTrue(TEXT("sealed caster identity"),FRuneRoomPayerTestAccess::SeedReservation(*F.Caster,*F.Room,*F.Item,Chain)!=0);
 const uint64 Id=FRuneRoomPayerTestAccess::Reserve(*F.Payer,*F.Caster,Chain);
 TestTrue(TEXT("payer admits reservation"),Id!=0);
 TestEqual(TEXT("reservation holds nothing"),FRuneRoomPayerTestAccess::Held(*F.Payer),0.f);
 TestEqual(TEXT("reservation does not debit raw"),F.Payer->GetCurrentChannel(),20.f);
 TestEqual(TEXT("free channel equals counter; no hold"),F.Payer->GetAvailableChannel(),20.f);
 // A competing valid spend grows the counter but must not corrupt the live reservation.
 TArray<FRune> Large=Chain;
 Large.Add(Chain[0]);
 if(!TestTrue(TEXT("competing chain within canonical length limit"),Large.Num()<=RuneTuning::Resonance_MaxChainLength)) return false;
 for(FRune& Rune:Large) Rune.Magnitude=RuneTuning::Resonance_MaxMagnitudePerRune;
 TestTrue(TEXT("competing spend admitted"),F.Payer->TrySpend(Large));
 TestEqual(TEXT("competing spend grows counter by rune count"),F.Payer->GetCurrentChannel(),20.f+Large.Num());
 FResonanceOverloadRecord Overload;
 TestFalse(TEXT("no competing overload recorded"),F.Payer->GetLastOverloadRecord(Overload));
 TestTrue(TEXT("reservation survives competing spend"),FRuneRoomPayerTestAccess::Prepare(*F.Payer,Id));
 const float Practice=F.Payer->GetPractice();
 FRuneRoomPayerTestAccess::Cancel(*F.Payer,Id); FRuneRoomPayerTestAccess::Cancel(*F.Payer,Id);
 TestEqual(TEXT("cancel cannot mint refund"),F.Payer->GetCurrentChannel(),20.f+Large.Num());
 TestEqual(TEXT("cancel cannot practice"),F.Payer->GetPractice(),Practice);
 TestEqual(TEXT("cancel releases hold"),FRuneRoomPayerTestAccess::Held(*F.Payer),0.f);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneActualWater,"Game.Runes.Physics.FullRoom.F3c.ActualCaster.WaterNonfracturing",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneActualWater::RunTest(const FString&)
{
 FRoomPayerFixture F; if(!TestTrue(TEXT("possessed initialized caster fixture"),F.Initialize())) return false;
 F.Loadout->DebugSetPendingChainForTesting(HeatChain()); const double Heat=F.Item->ThermalEnergy();
 const float Practice=F.Payer->GetPractice(),Channel=F.Payer->GetCurrentChannel();
 TestTrue(TEXT("actual cursor authenticated water hit produces effect"),F.Caster->CastAtCursor());
 TestTrue(TEXT("positive water heat, not a missing-controller fixture"),F.Item->ThermalEnergy()>Heat);
 TestEqual(TEXT("cast paid practice by rune count"),F.Payer->GetPractice(),Practice+1.f);
 TestEqual(TEXT("cast grew resonance by rune count"),F.Payer->GetCurrentChannel(),Channel+1.f);
 TestEqual(TEXT("paid chain cleared"),F.Loadout->GetPendingChain().Num(),0);
 double Budget=2000; TestFalse(TEXT("water never fractures"),F.Item->Fracture(Budget)); TestEqual(TEXT("no water fracture work"),Budget,2000.0);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneActualWaterChannels,"Game.Runes.Physics.FullRoom.F3c.ActualCaster.ImmediateAllMaterials",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneActualWaterChannels::RunTest(const FString&)
{
 FRoomPayerFixture F; if(!TestTrue(TEXT("actual possessed fixture"),F.Initialize())) return false;
 for(ERuneId Id:{ERuneId::Fehu,ERuneId::Spark,ERuneId::Raidho})
 {
  FRune R; R.Id=Id; R.Magnitude=1; F.Loadout->DebugSetPendingChainForTesting({R});
  const double Heat=F.Item->ThermalEnergy(),Charge=F.Item->ChargeGameplay,Kinetic=F.Item->KineticEnergy(),Magic=F.Room->Ledger.MagicJ;
  const float Practice=F.Payer->GetPractice(),Channel=F.Payer->GetCurrentChannel();
  TestTrue(TEXT("authenticated positive cursor cast"),F.Caster->CastAtCursor());
  if(Id==ERuneId::Fehu) TestTrue(TEXT("positive heat"),F.Item->ThermalEnergy()>Heat);
  if(Id==ERuneId::Spark) TestTrue(TEXT("positive separate charge"),F.Item->ChargeGameplay>Charge);
  if(Id==ERuneId::Raidho) TestTrue(TEXT("positive finite translation work"),F.Item->KineticEnergy()>Kinetic && RuneRoomSI::VectorFinite(F.Item->VelocityMs));
  TestEqual(TEXT("practice grows by rune count"),F.Payer->GetPractice(),Practice+1.f);
  TestEqual(TEXT("resonance grows by rune count"),F.Payer->GetCurrentChannel(),Channel+1.f);
  TestTrue(TEXT("independent cast budget bound"),F.Room->Ledger.MagicJ-Magic<=RuneRoomSI::CastBudgetJ+.01);
  F.Room->RecomputeLedger(); TestTrue(TEXT("independent ledger reconciles"),F.Room->Ledger.Reconcile());
 }
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePayerRevocation,"Game.Runes.Physics.FullRoom.F3c.Payer.UnregisterReplacementEpoch",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRunePayerRevocation::RunTest(const FString&)
{
 FRoomPayerFixture F; if(!TestTrue(TEXT("owned actor fixture"),F.Initialize())) return false;
 const auto Chain=HeatChain(); F.Loadout->DebugSetPendingChainForTesting(Chain); F.Payer->DebugSetStateForTesting(20,0);
 FRuneRoomPayerTestAccess::SeedReservation(*F.Caster,*F.Room,*F.Item,Chain);
 const uint64 Id=FRuneRoomPayerTestAccess::Reserve(*F.Payer,*F.Caster,Chain);
 TestTrue(TEXT("reservation exists before lifecycle exit"),Id!=0);
 TestEqual(TEXT("reservation holds nothing"),FRuneRoomPayerTestAccess::Held(*F.Payer),0.f);
 F.Payer->UnregisterComponent();
 TestTrue(TEXT("ended payer UObject still alive"),IsValid(F.Payer));
 TestEqual(TEXT("immediate escrow release"),FRuneRoomPayerTestAccess::Held(*F.Payer),0.f);
 TestFalse(TEXT("stale receipt cannot prepare"),FRuneRoomPayerTestAccess::Prepare(*F.Payer,Id));
 TestFalse(TEXT("caster reservation revoked"),FRuneRoomPayerTestAccess::HasReservation(*F.Caster));
 TestEqual(TEXT("no refund mint"),F.Payer->GetCurrentChannel(),20.f);
 TestEqual(TEXT("no cancelled practice"),F.Payer->GetPractice(),0.f);
 TestEqual(TEXT("unpaid chain preserved"),F.Loadout->GetPendingChain().Num(),Chain.Num());
 F.Payer->RegisterComponent(); TestFalse(TEXT("reregister never restores stale receipt"),FRuneRoomPayerTestAccess::Prepare(*F.Payer,Id));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePayerReentry,"Game.Runes.Physics.FullRoom.F3c.Payer.NotificationReplayReentry",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRunePayerReentry::RunTest(const FString&)
{
 FRoomPayerFixture F; if(!TestTrue(TEXT("owned actor fixture"),F.Initialize())) return false;
 auto* Listener=NewObject<URuneRoomPayerTestListener>(F.Pawn); Listener->Caster=F.Caster; Listener->bRecast=true;
 F.Payer->OnOverload.AddDynamic(Listener,&URuneRoomPayerTestListener::ReceiveOverload);
 F.Loadout->DebugSetPendingChainForTesting(HeatChain()); F.Payer->DebugSetStateForTesting(0,0);
 TestTrue(TEXT("real zero-channel cast admitted without overload"),F.Caster->CastAtCursor());
 TestEqual(TEXT("overload notification never fires"),Listener->Calls,0);
 FResonanceOverloadRecord Record;
 TestFalse(TEXT("no overload record"),F.Payer->GetLastOverloadRecord(Record));
 TestEqual(TEXT("practice grows by rune count"),F.Payer->GetPractice(),1.f);
 TestEqual(TEXT("resonance grows by rune count"),F.Payer->GetCurrentChannel(),1.f);
 TestEqual(TEXT("paid chain cleared"),F.Loadout->GetPendingChain().Num(),0);
 TestFalse(TEXT("empty-chain reentry does not repay"),F.Caster->CastAtCursor());
 TestEqual(TEXT("reentry cannot practice"),F.Payer->GetPractice(),1.f);
 TestEqual(TEXT("reentry cannot grow resonance"),F.Payer->GetCurrentChannel(),1.f);
 FRuneRoomPayerTestAccess::CancelCaster(*F.Caster);
 TestEqual(TEXT("cancel replay cannot notify"),Listener->Calls,0);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneActualMiss,"Game.Runes.Physics.FullRoom.F3c.ActualCaster.NoopMissAdmissionFailure",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneActualMiss::RunTest(const FString&)
{
 FRoomPayerFixture F; if(!TestTrue(TEXT("possessed fixture"),F.Initialize())) return false;
 // Prove the same controller/cached loadout can produce an authenticated hit first.
 F.Loadout->DebugSetPendingChainForTesting(HeatChain()); TestTrue(TEXT("positive control hit"),F.Caster->CastAtCursor());
 F.Payer->DebugSetStateForTesting(20,0); const double Heat=F.Item->ThermalEnergy(),Magic=F.Room->Ledger.MagicJ;
 F.Loadout->DebugSetPendingChainForTesting(HeatChain()); F.PC->SetControlRotation(FRotator(0,180,0));
 TestFalse(TEXT("genuine trace miss"),F.Caster->CastAtCursor());
 TestEqual(TEXT("miss channel unchanged"),F.Payer->GetCurrentChannel(),20.f);
 TestEqual(TEXT("miss practice unchanged"),F.Payer->GetPractice(),0.f);
 TestEqual(TEXT("miss ledger unchanged"),F.Room->Ledger.MagicJ,Magic);
 TestEqual(TEXT("miss heat unchanged"),F.Item->ThermalEnergy(),Heat);
 TestEqual(TEXT("miss chain retained"),F.Loadout->GetPendingChain().Num(),1);
 F.PC->SetControlRotation(FRotator::ZeroRotator);
 FRune Noop; Noop.Id=ERuneId::Ansuz; Noop.Magnitude=1; F.Loadout->DebugSetPendingChainForTesting({Noop});
 TestFalse(TEXT("authenticated hit with no SI effect"),F.Caster->CastAtCursor());
 TestEqual(TEXT("noeffect channel unchanged"),F.Payer->GetCurrentChannel(),20.f);
 TestEqual(TEXT("noeffect practice unchanged"),F.Payer->GetPractice(),0.f);
 TestEqual(TEXT("noeffect chain retained"),F.Loadout->GetPendingChain().Num(),1);
 TestEqual(TEXT("noeffect escrow released"),FRuneRoomPayerTestAccess::Held(*F.Payer),0.f);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePayerEndPlay,"Game.Runes.Physics.FullRoom.F3c.Payer.AliveEndPlayRevocation",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRunePayerEndPlay::RunTest(const FString&)
{
 for(int32 Authority=0;Authority<3;++Authority)
 {
  FRoomPayerFixture F; if(!TestTrue(TEXT("begun-play authority fixture"),F.Initialize())) return false;
  const auto Chain=HeatChain(); F.Loadout->DebugSetPendingChainForTesting(Chain); F.Payer->DebugSetStateForTesting(20,0);
  FRuneRoomPayerTestAccess::SeedReservation(*F.Caster,*F.Room,*F.Item,Chain);
  const uint64 Id=FRuneRoomPayerTestAccess::Reserve(*F.Payer,*F.Caster,Chain);
  TestTrue(TEXT("sealed pending debit prepares"),FRuneRoomPayerTestAccess::Prepare(*F.Payer,Id));
  UActorComponent* Ended=Authority==0?static_cast<UActorComponent*>(F.Payer):Authority==1?static_cast<UActorComponent*>(F.Caster):static_cast<UActorComponent*>(F.Loadout);
  Ended->EndPlay(EEndPlayReason::RemovedFromWorld);
  TestTrue(TEXT("ended UObject remains valid"),IsValid(Ended));
  TestFalse(TEXT("ended authority cannot pay stale handle"),FRuneRoomPayerTestAccess::Prepare(*F.Payer,Id));
  TestEqual(TEXT("immediate logical escrow release"),FRuneRoomPayerTestAccess::Held(*F.Payer),0.f);
  TestEqual(TEXT("cancelled channel no mint"),F.Payer->GetCurrentChannel(),20.f);
  TestEqual(TEXT("cancelled practice no debit"),F.Payer->GetPractice(),0.f);
 }
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePayerSnapshot,"Game.Runes.Physics.FullRoom.F3c.ActualCaster.ChainSnapshotReplacement",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRunePayerSnapshot::RunTest(const FString&)
{
 FRoomPayerFixture F; if(!TestTrue(TEXT("authority fixture"),F.Initialize())) return false;
 const auto Chain=HeatChain(); F.Loadout->DebugSetPendingChainForTesting(Chain); F.Payer->DebugSetStateForTesting(20,0,true);
 FRuneRoomPayerTestAccess::SeedReservation(*F.Caster,*F.Room,*F.Item,Chain);
 const uint64 Id=FRuneRoomPayerTestAccess::Reserve(*F.Payer,*F.Caster,Chain);
 TestEqual(TEXT("reservation holds nothing"),FRuneRoomPayerTestAccess::Held(*F.Payer),0.f);
 F.Payer->SetDragonBloodActive(false); F.Payer->Recover(1);
 // Same contents, distinct revision: payment frozen, replacement chain not erased.
 F.Loadout->DebugSetPendingChainForTesting(Chain); const float Before=F.Payer->GetCurrentChannel();
 TestTrue(TEXT("snapshot survives ordinary edit and DB transition"),FRuneRoomPayerTestAccess::Commit(*F.Payer,Id));
 TestEqual(TEXT("frozen additive growth"),F.Payer->GetCurrentChannel(),Before+Chain.Num());
 TestFalse(TEXT("commit replay cannot prepare"),FRuneRoomPayerTestAccess::Prepare(*F.Payer,Id));
 TestTrue(TEXT("receipt consumed once"),FRuneRoomPayerTestAccess::HasNotification(*F.Payer,Id));
 TestFalse(TEXT("notification replay refused"),FRuneRoomPayerTestAccess::HasNotification(*F.Payer,Id));
 FRuneRoomPayerTestAccess::CancelCaster(*F.Caster);
 TestEqual(TEXT("distinct chain revision retained"),F.Loadout->GetPendingChain().Num(),1);
 return true;
}
#endif
