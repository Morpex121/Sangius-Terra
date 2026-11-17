#include "Misc/AutomationTest.h"
#include "RuneRoomCastFunding.h"
#include "RuneRoomRigidBody.h"
#include "RunePhysicsTestRoom.h"
#include "RunePhysicsTestItem.h"
#include "RuneCasterComponent.h"
#include "RuneLoadoutComponent.h"
#include "ResonanceComponent.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "UObject/UObjectGlobals.h"
#include "RHI.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneF3cFundingReplayCancel,"Game.Runes.Physics.FullRoom.F3c.FundingReplayCancel",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneF3cFundingReplayCancel::RunTest(const FString&)
{
 RuneRoomCastFunding::FBank Bank; int32 Debits=0,Releases=0;
 TestFalse(TEXT("caller amount alone cannot authorize"),Bank.Begin(12000));
 auto Pay=[&]() { ++Debits; return true; }; auto Finish=[&]() { ++Releases; };
 TestTrue(TEXT("sealed source begins"),Bank.Begin(12000,Pay,Finish));
 const uint64 First=Bank.Hold(3000);
 TestTrue(TEXT("reservation created"),First!=0);
 TestEqual(TEXT("duplicate admission for same cast rejected"),Bank.Hold(3000),uint64(0));
 TestTrue(TEXT("bind once"),Bank.Bind(First)); TestFalse(TEXT("bind replay"),Bank.Bind(First));
 Bank.End(); TestEqual(TEXT("admission does not pay"),Debits,0);
 double Source=-1,Unused=-1;
 TestTrue(TEXT("deferred settlement"),Bank.Settlement(First,500,Source,Unused));
 TestEqual(TEXT("authorized source"),Source,3000.0); TestEqual(TEXT("explicit unused sink"),Unused,2500.0);
 TestFalse(TEXT("partial debit cannot certify full source"),Bank.Commit(First,500));
 TestTrue(TEXT("genuine commit pays once"),Bank.Commit(First,Source));
 TestFalse(TEXT("receipt replay rejected"),Bank.Commit(First,Source));
 TestEqual(TEXT("one debit"),Debits,1); TestEqual(TEXT("finish deferred past publication"),Releases,0);
 Bank.CompleteCommit(); Bank.CompleteCommit(); TestEqual(TEXT("finish once"),Releases,1);
 TestTrue(TEXT("new cast"),Bank.Begin(12000,Pay,Finish));
 const uint64 Second=Bank.Hold(3000); TestTrue(TEXT("second bind"),Bank.Bind(Second)); Bank.End();
 Bank.Cancel(Second); Bank.Cancel(Second); Bank.CompleteCommit();
 TestEqual(TEXT("cancel has no debit"),Debits,1); TestEqual(TEXT("cancel once"),Releases,2);
 TestFalse(TEXT("cancel has no source"),Bank.Settlement(Second,0,Source,Unused));
 TestTrue(TEXT("unpayable admission"),Bank.Begin(12000,[](){return false;},Finish));
 const uint64 Third=Bank.Hold(3000); TestTrue(TEXT("third bind"),Bank.Bind(Third)); Bank.End();
 TestFalse(TEXT("payer refusal prevents commit"),Bank.Commit(Third,3000)); Bank.Cancel(Third); Bank.CompleteCommit();
 TestEqual(TEXT("failed payment release"),Releases,3);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneF3cRotationLedger,"Game.Runes.Physics.FullRoom.F3c.RotationLedger",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneF3cRotationLedger::RunTest(const FString&)
{
 using namespace RuneRoomRigidBody;
 FMassProperties Mass; Mass.MassKg=2; Mass.VolumeM3=1; Mass.BodyInertia={2,3,4,0,0,0};
 FState Before; Before.AngularMomentumWorld=FVector3d(0,0,4);
 FState After; double Work=-1; EFailure Failure;
 TestTrue(TEXT("off COM cast impulse"),ApplyImpulse(Mass,Before,FVector3d(1,0,0),FVector3d(0,2,0),After,Work,Failure));
 TestEqual(TEXT("full translation plus spin work"),Work,3.5);
 TestTrue(TEXT("spin updated not discarded"),After.AngularMomentumWorld==FVector3d(0,0,6));
 FEnergy A,B;
 TestTrue(TEXT("before energy"),Energy(Mass,Before,FVector3d::ZeroVector,A,Failure));
 TestTrue(TEXT("candidate energy"),Energy(Mass,After,FVector3d::ZeroVector,B,Failure));
 TestTrue(TEXT("incremental full energy ledger"),RuneRoomSI::IncrementalEnergyValid(B.MechanicalJ()-A.MechanicalJ()-Work,Work));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneF3cHitRegion,"Game.Runes.Physics.FullRoom.F3c.LocalHitRegion",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneF3cHitRegion::RunTest(const FString&)
{
 FIntVector Low,High;
 TestTrue(TEXT("far finite hit clamps before integer conversion"),ARunePhysicsTestRoom::SelectFractureRegion(FIntVector(64,64,128),FVector::ZeroVector,FVector(.01),FVector(1.e30),Low,High));
 TestTrue(TEXT("bounded corner region"),Low==FIntVector(48,48,112) && High==FIntVector(63,63,127));
 TestFalse(TEXT("invalid cell dimensions refused"),ARunePhysicsTestRoom::SelectFractureRegion(FIntVector(64,64,128),FVector::ZeroVector,FVector::ZeroVector,FVector::ZeroVector,Low,High));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneF3cPublicForgery,"Game.Runes.Physics.FullRoom.F3c.ActorCasterForgery",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneF3cPublicForgery::RunTest(const FString&)
{
 const auto Initialization=UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(false).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false);
 UWorld* World=UWorld::CreateWorld(EWorldType::Game,false,MakeUniqueObjectName(GetTransientPackage(),UWorld::StaticClass(),TEXT("F3cForgeryFixture")),GetTransientPackage(),false,GMaxRHIFeatureLevel,&Initialization);
 if(!TestNotNull(TEXT("fixture world"),World)) return false;
 auto* Room=World->SpawnActor<ARunePhysicsTestRoom>(); auto* Item=World->SpawnActor<ARunePhysicsTestItem>();
 auto* Pawn=World->SpawnActor<APawn>();
 auto* Caster=NewObject<URuneCasterComponent>(Pawn); Pawn->AddInstanceComponent(Caster); Caster->RegisterComponent();
 auto* Loadout=NewObject<URuneLoadoutComponent>(Pawn); Pawn->AddInstanceComponent(Loadout); Loadout->RegisterComponent();
 auto* Payer=NewObject<UResonanceComponent>(Pawn); Pawn->AddInstanceComponent(Payer); Payer->RegisterComponent();
 Item->Configure(TEXT("auth-fixture"),EMaterialType::Stone,.01,.1,Room); Room->bSourcesReady=true;
 TArray<FRune> Chain; FRune Rune; Rune.Id=ERuneId::Fehu; Chain.Add(Rune); Loadout->DebugSetPendingChainForTesting(Chain);
 const double Temperature=Item->TemperatureK; const float Practice=Payer->GetPractice();
 FRuneCastContext Context; Context.CastDirection=FVector(1,0,0); Context.HitPosition=FVector::ZeroVector;
 TestFalse(TEXT("caller context cannot mint authenticated source"),Item->ApplyRoomCast(Chain,Context).AnyEffect());
 FRuneEffectPackage Package; Package.TemperatureDelta=1;
 TestFalse(TEXT("direct package cannot bypass payer"),Item->ApplyBudgetedPackage(Package,12000));
 TestFalse(TEXT("fracture direct call cannot mint source"),Room->QueueCertifiedFracture(*Item,3000));
 TestEqual(TEXT("forgery leaves temperature"),Item->TemperatureK,Temperature);
 TestEqual(TEXT("forgery leaves practice"),Payer->GetPractice(),Practice);
 TestEqual(TEXT("forgery leaves magic ledger"),Room->Ledger.MagicJ,0.0);
 TestFalse(TEXT("real caster missing controller is no effect"),Caster->CastAtCursor());
 TestEqual(TEXT("failure retains chain"),Loadout->GetPendingChain().Num(),1);
 TestEqual(TEXT("failure no payment"),Payer->GetPractice(),Practice);
 World->DestroyWorld(false); return true;
}
#endif
