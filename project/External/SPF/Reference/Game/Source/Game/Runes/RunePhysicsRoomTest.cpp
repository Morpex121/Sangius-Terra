#include "RunePhysicsRoomSI.h"
#include "RunePhysicsTestRoom.h"
#include "RunePhysicsTestItem.h"
#include "RuneMatrix.h"
#include "RuneTypes.h"
#include "RuneCasterComponent.h"
#include "RuneLoadoutComponent.h"
#include "ResonanceComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Components/SceneComponent.h"
#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "UObject/UObjectGlobals.h"
#include "RHI.h"
#include "DynamicRHI.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "RuneRoomGeneratedLifecycle.h"
#include "Engine/Engine.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomMathTest,"Game.Runes.Physics.Room.SIContracts",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRoomMathTest::RunTest(const FString& Parameters)
{
 for(EMaterialType M:{EMaterialType::Wood,EMaterialType::Stone,EMaterialType::Metal,EMaterialType::Water})
 {
  const auto Profile=FRuneRoomMaterial::For(M);
  TestTrue(TEXT("explicit valid SI material"),Profile.Valid());
  TestTrue(TEXT("volume density defines positive kg"),.01*Profile.Density>0);
 }
 TestFalse(TEXT("unsupported material invalid, not default Pass"),FRuneRoomMaterial::For(EMaterialType::Air).Valid());
 TArray<double> Mass;
 TestTrue(TEXT("mass allocation succeeds"),RuneRoomSI::SplitMass(58.5,4,Mass));
 double Sum=0; for(double M:Mass) Sum+=M;
 TestTrue(TEXT("all mass allocated"),FMath::Abs(Sum-58.5)<1.e-10);
 TestFalse(TEXT("NaN mass rejected"),RuneRoomSI::SplitMass(std::numeric_limits<double>::quiet_NaN(),4,Mass));
 TestTrue(TEXT("invalid allocation leaves no children"),Mass.IsEmpty());
 const double Q=RuneRoomSI::PairHeat(400,300,100,200,2,.01,.02,.01);
 TestTrue(TEXT("signed Fourier contact Joules"),Q>0);
 TestTrue(TEXT("contact equal opposite"),FMath::Abs((100*(400-Q/100)+200*(300+Q/200))-100000)<1.e-8);
 TestTrue(TEXT("equalization cap"),RuneRoomSI::PairHeat(400,300,100,200,2000,1,.001,1)<=100/(1./100+1./200));
 TestFalse(TEXT("invalid heat never becomes zero Pass"),RuneRoomSI::Finite(RuneRoomSI::PairHeat(400,300,0,200,2,.01,.02,.01)));
 FRuneRoomLedger Ledger; Ledger.InitialJ=100; Ledger.ThermalJ=100;
 TestTrue(TEXT("closed energy accepted"),Ledger.Reconcile());
 Ledger.KineticJ=1; TestFalse(TEXT("unfunded energy fails"),Ledger.Reconcile());
 Ledger.ExternalJ=1; TestTrue(TEXT("external work accounts exactly"),Ledger.Reconcile());
 Ledger.ThermalJ=std::numeric_limits<double>::quiet_NaN(); TestFalse(TEXT("nonfinite never Pass"),Ledger.Reconcile());
 TestTrue(TEXT("mass aware impulse Joules"),FMath::Abs(RuneRoomSI::ImpulseWork(10,FVector::ZeroVector,FVector(2,0,0))-20)<1.e-9);
 return true;
}
namespace
{
class FRoomSourceReadinessLatent final : public IAutomationLatentCommand
{
public:
 FRoomSourceReadinessLatent(UWorld* InWorld,ARunePhysicsTestRoom* InRoom,FAutomationTestBase* InTest,TFunction<void()> InContinue)
  :World(InWorld),Room(InRoom),Test(InTest),Continue(MoveTemp(InContinue)),Start(FPlatformTime::Seconds()) { World->AddToRoot(); }
 virtual bool Update() override
 {
  const double Elapsed=FPlatformTime::Seconds()-Start;
  Room->PumpSourcePreparation();
  Room->PumpGeneratedVisuals();
  const bool Done=Room->bSourcesReady || Elapsed>=60.0;
  if(Done || Elapsed>=NextReport)
  {
   UE_LOG(LogTemp,Display,TEXT("REALRHI readiness elapsed=%g ready=%d stopped=%d timeout=%d backend=%s can-render=%d"),Elapsed,Room->bSourcesReady,Room->IsStopped(),Elapsed>=60.0,GDynamicRHI?GDynamicRHI->GetName():TEXT("none"),FApp::CanEverRender());
   for(const auto& Item:Room->Items) if(Item)
    UE_LOG(LogTemp,Display,TEXT("REALRHI source %s"),*Item->SourceReadinessDiagnosticForTest());
   NextReport=Elapsed+5.0;
  }
  if(!Done) return false;
  Test->TestTrue(TEXT("bounded real-RHI certified original readiness"),Room->bSourcesReady);
  if(Room->bSourcesReady) Continue();
  else World->DestroyWorld(false);
  World->RemoveFromRoot();
  return true;
 }
private:
 UWorld* World;
 ARunePhysicsTestRoom* Room;
 FAutomationTestBase* Test;
 TFunction<void()> Continue;
 double Start,NextReport=0;
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomRuntimeTest,"Game.Runes.Physics.Room.RuntimeCategories",EAutomationTestFlags::EditorContext|EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FRuneRoomRuntimeTest::RunTest(const FString& Parameters)
{
 const FName StandWorldName=MakeUniqueObjectName(GetTransientPackage(),UWorld::StaticClass(),TEXT("RuneSIStandAutomation"));
 const auto Initialization=UWorld::InitializationValues().AllowAudioPlayback(false).RequiresHitProxies(false).CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).SetTransactional(false);
 UWorld* World=UWorld::CreateWorld(EWorldType::Game,false,StandWorldName,GetTransientPackage(),false,GMaxRHIFeatureLevel,&Initialization);
 if(!TestNotNull(TEXT("isolated world"),World)) return false;
 TestNotNull(TEXT("transient world settings initialized exactly once"),World->GetWorldSettings());
 auto* Room=World->SpawnActor<ARunePhysicsTestRoom>();
 if(!TestNotNull(TEXT("room actor"),Room)) { World->DestroyWorld(false); return false; }
 Room->DispatchBeginPlay();
 ADD_LATENT_AUTOMATION_COMMAND(FRoomSourceReadinessLatent(World,Room,this,[this,World,Room]()
 {
 auto ExecuteAssertions=[this,World,Room]() -> bool
 {
 TestTrue(TEXT("certified original sources prepared"),Room->bSourcesReady);
 TestEqual(TEXT("twenty original bodies"),Room->Items.Num(),20);
 const auto Originals=Room->Items;
 const TCHAR* ExpectedIds[]={TEXT("tree"),TEXT("stone"),TEXT("bar"),TEXT("water-proxy")};
 const EMaterialType ExpectedMaterials[]={EMaterialType::Wood,EMaterialType::Stone,EMaterialType::Metal,EMaterialType::Water};
 for(int32 I=0; I<20 && I<Originals.Num(); ++I)
 {
  TestEqual(TEXT("stable item ID"),Originals[I]->GetStableItemId(),FString::Printf(TEXT("%s-%02d"),ExpectedIds[I/5],I%5+1));
  TestEqual(TEXT("explicit material category"),Originals[I]->Material,ExpectedMaterials[I/5]);
  TestTrue(TEXT("persistent per-item error flags initialized"),Originals[I]->Diagnostics.Num()==15 && Originals[I]->ErrorFlags==0);
  TestTrue(TEXT("non-cubic form has visible render form"),Originals[I]->MeshParts.Num()>=1);
 }
 TestTrue(TEXT("room has six enclosure architecture parts"),Room->Architecture.Num()==6);
 if(Originals.Num()!=20) { World->DestroyWorld(false); return false; }
 TArray<FRune> ShellChain; FRune ShellRune; ShellRune.Id=ERuneId::Fehu; ShellChain.Add(ShellRune);
 const auto ShellCast=URuneMatrix::CastChainAtActorDetailed(Room,ShellChain,FRuneCastContext());
 TestTrue(TEXT("dedicated shell rejected before legacy"),ShellCast.bRejected && !ShellCast.bLegacyPath);
 TestFalse(TEXT("shell not hidden"),Room->IsHidden());
 TestFalse(TEXT("shell cannot be damaged"),Room->CanBeDamaged());
 auto* Fallback=World->SpawnActor<ARunePhysicsTestItem>();
 Fallback->Configure(TEXT("override-fallback"),EMaterialType::Wood,.09,1.1,Room);
 Fallback->VisualMesh=FSoftObjectPath(TEXT("/Game/DoesNotExist/Missing"));
 Fallback->BuildShape();
 TestTrue(TEXT("invalid visual override retains bounded fallback"),Fallback->MeshParts.Num()>0 && Fallback->bVisualProvisional);
 Fallback->Destroy();
 Room->Tick(0.4f);
 TestFalse(TEXT("spawn frame delta excluded before room clock starts"),Room->IsStopped());
 Room->Tick(float(RuneRoomSI::Step));
 TestFalse(TEXT("normal frame after clock start executes"),Room->IsStopped());
 for(ARunePhysicsTestItem* Item:Originals)
 {
  TestTrue(TEXT("runtime render parts"),Item && Item->MeshParts.Num()>0);
  TestTrue(TEXT("every category persists"),Item && Item->Diagnostics.Num()==15);
  if(!Item) continue;
  TestTrue(TEXT("mass equals explicit volume*density"),FMath::Abs(Item->MassKg-Item->Volume*Item->Profile.Density)<1.e-9);
  TestTrue(TEXT("automation Unknown before external execution"),Item->Diagnostics.FindChecked(int32(ERunePhysicsTestItemError::Automation)).Phase==ERunePhysicsTestItemPhase::Unknown);
 }
 for(int32 I=0; I<120; ++I) Room->Step(RuneRoomSI::Step);
 TestFalse(TEXT("fixed step room not stopped"),Room->IsStopped());
 TestTrue(TEXT("enforced closed room ledger"),Room->Ledger.Reconcile());
 ARunePhysicsTestItem* Tree=Originals[0];
 const double BeforeDrag=Tree->KineticEnergy();
 TestFalse(TEXT("drag initially released"),Room->IsDragging());
 TestTrue(TEXT("F drag acquisition state"),Room->BeginDrag(Tree,250));
 TestTrue(TEXT("F drag held state"),Room->IsDragging());
 TestTrue(TEXT("drag deterministic hook"),Room->ApplyDragTarget(*Tree,Tree->PositionM+FVector(0,0,1),RuneRoomSI::Step));
 Room->ReleaseDrag();
 TestFalse(TEXT("F drag release state"),Room->IsDragging());
 TestTrue(TEXT("drag work attributed"),FMath::Abs(Room->Ledger.ExternalJ-(Tree->KineticEnergy()-BeforeDrag))<1.e-8);
 TestTrue(TEXT("drag force bounded"),Tree->VelocityMs.Size()<=8);
 TestFalse(TEXT("nonfinite drag rejected"),Room->ApplyDragTarget(*Tree,FVector(std::numeric_limits<double>::quiet_NaN(),0,0),RuneRoomSI::Step));
 Room->Step(RuneRoomSI::Step);
 TestTrue(TEXT("drag energy conserved by executor"),Room->Ledger.Reconcile());
 // Real owned, registered and begun-play gameplay authority; never inject a hit receipt.
 auto* Pawn=World->SpawnActor<APawn>(); auto* PC=World->SpawnActor<APlayerController>();
 if(!TestNotNull(TEXT("caster pawn"),Pawn) || !TestNotNull(TEXT("possessing controller"),PC)) { World->DestroyWorld(false); return false; }
 auto* Root=NewObject<USceneComponent>(Pawn); Pawn->AddInstanceComponent(Root); Pawn->SetRootComponent(Root); Root->RegisterComponent();
 auto* Loadout=NewObject<URuneLoadoutComponent>(Pawn); Pawn->AddInstanceComponent(Loadout); Loadout->RegisterComponent();
 auto* Payer=NewObject<UResonanceComponent>(Pawn); Pawn->AddInstanceComponent(Payer); Payer->RegisterComponent();
 auto* Caster=NewObject<URuneCasterComponent>(Pawn); Pawn->AddInstanceComponent(Caster); Caster->RegisterComponent();
 Pawn->DispatchBeginPlay(); PC->DispatchBeginPlay(); PC->Possess(Pawn); PC->SetViewTarget(Pawn);
 auto CursorCast=[&](ARunePhysicsTestItem& Item,ERuneId Id)
 {
  // Stand just outside this item's visible radius, pointing to its current SI centre.
  Pawn->SetActorLocation(Item.PositionM*100-FVector(Item.Radius*100+25,0,0)); PC->SetControlRotation(FRotator::ZeroRotator);
  FRune R; R.Id=Id; R.Magnitude=1; Loadout->DebugSetPendingChainForTesting({R});
  const float Practice=Payer->GetPractice(); const bool Hit=Caster->CastAtCursor();
  TestTrue(TEXT("actual authenticated cursor effect"),Hit);
  TestEqual(TEXT("one canonical practice debit per effect"),Payer->GetPractice(),Practice+RuneTuning::Resonance_PracticePerCast);
  TestEqual(TEXT("paid chain cleared"),Loadout->GetPendingChain().Num(),0);
  return Hit;
 };
 for(ARunePhysicsTestItem* Item:Originals)
 {
  const double T=Item->TemperatureK,Charge=Item->ChargeGameplay,Kinetic=Item->KineticEnergy();
  const double Magic=Room->Ledger.MagicJ;
  CursorCast(*Item,ERuneId::Fehu); CursorCast(*Item,ERuneId::Spark); CursorCast(*Item,ERuneId::Raidho);
  TestTrue(TEXT("temperature moves on each item"),Item->TemperatureK>T);
  TestTrue(TEXT("charge stays separate gameplay channel"),Item->ChargeGameplay>Charge);
  TestTrue(TEXT("kinetic effect finite and nonzero"),RuneRoomSI::VectorFinite(Item->VelocityMs) && Item->KineticEnergy()>Kinetic);
  TestTrue(TEXT("three independently bounded cast budgets"),Room->Ledger.MagicJ-Magic<=3*RuneRoomSI::CastBudgetJ+.01);
 }
 Room->RecomputeLedger(); TestTrue(TEXT("all-material casts reconcile"),Room->Ledger.Reconcile());
 for(ARunePhysicsTestItem* Item:Originals) TestTrue(TEXT("cast category observed on every material"),Item->Diagnostics.FindChecked(int32(ERunePhysicsTestItemError::Cast)).Phase==ERunePhysicsTestItemPhase::Pass);
 const double MagicBefore=Room->Ledger.MagicJ;
 const double HeatBefore=Originals[5]->ThermalEnergy();
 CursorCast(*Originals[5],ERuneId::Fehu);
 TestTrue(TEXT("cast visible temperature effect"),Originals[5]->ThermalEnergy()!=HeatBefore);
 TestTrue(TEXT("budget no excess"),FMath::Abs(Room->Ledger.MagicJ-MagicBefore)<=RuneRoomSI::CastBudgetJ+.01);
 TArray<FRune> Chain; FRune Rune; Rune.Id=ERuneId::Fehu; Chain.Add(Rune);
 const auto Bypass=URuneMatrix::CastChainAtActorDetailed(Originals[5],Chain,FRuneCastContext());
 TestTrue(TEXT("unauthenticated direct dispatcher rejected"),Bypass.bRejected && !Bypass.AnyEffect());
 double ParentMass=Tree->MassKg, Budget=2000;
 const int32 BeforeCount=Room->Items.Num();
 const float FracturePractice=Payer->GetPractice();
 Pawn->SetActorLocation(Tree->PositionM*100-FVector(Tree->Radius*100+25,0,0)); PC->SetControlRotation(FRotator::ZeroRotator);
 FRune Hot; Hot.Id=ERuneId::Fehu; Hot.Magnitude=10; FRune Cold; Cold.Id=ERuneId::Isa; Cold.Magnitude=10; Loadout->DebugSetPendingChainForTesting({Hot,Cold,Hot});
 TestTrue(TEXT("procedural source tree authenticated fracture admission"),Caster->CastAtCursor());
 // Positive publication assertions remain strict: native gate is closed until F5,
 // so this suite is NOT source-accepted or silently skipped to manufacture a pass.
 for(int32 I=0;I<4096 && Tree->bActive && !Room->IsStopped();++I) Room->Tick(float(RuneRoomSI::Step));
 Budget-=Room->Ledger.FractureJ;
 TestTrue(TEXT("fracture debit exactly once after genuine commit"),Payer->GetPractice()==FracturePractice+3.f); // 3-rune chain {Hot,Cold,Hot}: practice +1/rune (owner 2026-11-23)
 TestFalse(TEXT("source parent retired"),Tree->bActive);
 TestEqual(TEXT("source fracture cost"),Budget,2000.0-Tree->FractureCost());
 double ChildrenMass=0; FVector ChildrenMomentum=FVector::ZeroVector;
 TArray<ARunePhysicsTestItem*> Children;
 for(ARunePhysicsTestItem* Item:Room->Items) if(Item && !Originals.Contains(Item)) Children.Add(Item);
 for(ARunePhysicsTestItem* Child:Children)
 {
  TestTrue(TEXT("fragment has interior faces"),Child->bHasInteriorFaces);
  TestTrue(TEXT("fragment two material slots"),Child->MeshParts[0]->GetNumMaterials()==2);
  TestTrue(TEXT("fragment query only; SI fallback"),Child->MeshParts[0]->GetCollisionEnabled()==ECollisionEnabled::QueryOnly);
 }
 double WaterBudget=2000;
 TestFalse(TEXT("water never creates solid fragments"),Originals[15]->Fracture(WaterBudget));
 TestEqual(TEXT("water budget unchanged"),WaterBudget,2000.0);
 for(ARunePhysicsTestItem* Child:Children) { ChildrenMass+=Child->MassKg; ChildrenMomentum+=Child->MassKg*Child->VelocityMs; }
 TestTrue(TEXT("source children preserve mass"),FMath::Abs(ChildrenMass-ParentMass)<1.e-8);
 TestEqual(TEXT("source creates two children"),Children.Num(),2);
 TestEqual(TEXT("retired parent removed and two children present"),Room->Items.Num(),BeforeCount-1+2);
 // Unsupported geometry spends no fracture creation work.
 Room->RecomputeLedger(); TestTrue(TEXT("fracture closed energy"),Room->Ledger.Reconcile());
 Tree->SetDiagnostic(ERunePhysicsTestItemError::Heat,TEXT("injected failure"),TEXT("test"));
 Tree->Diagnose(ERunePhysicsTestItemError::Heat,ERunePhysicsTestItemPhase::Pass,TEXT("later observation"),TEXT("test"));
 TestTrue(TEXT("failure remains sticky"),Tree->Diagnostics.FindChecked(int32(ERunePhysicsTestItemError::Heat)).Phase==ERunePhysicsTestItemPhase::Fail);
 TestTrue(TEXT("flag persists"),(Tree->ErrorFlags&int32(ERunePhysicsTestItemError::Heat))!=0);
 TestFalse(TEXT("failed inactive body ineligible"),Tree->IsDragEligible());
 Room->Ledger.ExternalJ+=100;
 Room->Step(RuneRoomSI::Step);
 TestTrue(TEXT("unfunded residual stops executor"),Room->IsStopped());
 for(ARunePhysicsTestItem* Item:Room->Items) if(Item) TestTrue(TEXT("ledger flags visible persistently"),(Item->ErrorFlags&int32(ERunePhysicsTestItemError::Ledger))!=0);
 World->DestroyWorld(false); return true;
 };
 ExecuteAssertions();
 }));
 return true;
}
#endif
