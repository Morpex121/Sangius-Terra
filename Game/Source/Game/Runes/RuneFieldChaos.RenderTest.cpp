#include "RuneFieldChaos.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "EngineGlobals.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Actor.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "PBDRigidsSolver.h"
#include "RHI.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
class FRenderedFieldCommand final : public IAutomationLatentCommand
{
public:
 explicit FRenderedFieldCommand(FAutomationTestBase* InTest) : Test(InTest) {}
 ~FRenderedFieldCommand() override { Cleanup(); }
 bool Update() override
 {
  const double Now=FPlatformTime::Seconds();
  if (!Started) { Started=Now; }
  if (Now-Started>60) { Test->AddError(TEXT("Rendered fixture timed out waiting for normal game-world callbacks")); Cleanup(); return true; }
  if (!World.IsValid())
  {
   for (const FWorldContext& Context:GEngine->GetWorldContexts())
   {
    if (Context.WorldType==EWorldType::Game && Context.World()) { World=Context.World(); break; }
   }
   if (!World.IsValid()) { return false; }
   if (GUsingNullRHI) { Test->AddError(TEXT("Rendered fixture refuses NullRHI")); return true; }
   Rate=IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"));
   OldRate=Rate->GetFloat(); Rate->Set(30.0f,ECVF_SetByCode);
   Viewport=World->GetGameViewport();
   if (!Viewport.IsValid()) { Test->AddError(TEXT("Rendered fixture requires game viewport")); Cleanup(); return true; }
   DrawHandle=Viewport->OnEndDraw().AddRaw(this,&FRenderedFieldCommand::OnViewportDraw);
   OldAsyncDt=World->GetPhysicsScene()->GetSolver()->GetAsyncDeltaTime();
   World->GetPhysicsScene()->GetSolver()->EnableAsyncMode(1.0/120);
   ChangedSolver=true;
   Rows=TEXT("["); Warmup=Now; return false;
  }
  if (!Controller)
  {
   if (Now-Warmup<1) { return false; }
   const int32 N=Counts[Cell/3];
   UStaticMesh* Mesh=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
   if (!Mesh) { Test->AddError(TEXT("Missing engine cube")); Cleanup(); return true; }
   Bodies.Reserve(N);
   TArray<UStaticMeshComponent*> Admission; Admission.Reserve(N);
   for (int32 I=0;I<N;++I)
   {
    AActor* Actor=World->SpawnActor<AActor>();
    UStaticMeshComponent* Body=NewObject<UStaticMeshComponent>(Actor);
    Actor->SetRootComponent(Body); Body->SetStaticMesh(Mesh);
    Body->SetWorldScale3D(FVector(.01));
    const double Angle=2*PI*I/N;
    Body->SetWorldLocation(FVector(200*FMath::Cos(Angle),200*FMath::Sin(Angle),10000));
    Body->SetCollisionEnabled(ECollisionEnabled::PhysicsOnly); Body->SetEnableGravity(false);
    Body->SetLinearDamping(0); Body->SetAngularDamping(0);
    Body->RegisterComponent(); Body->SetSimulatePhysics(true);
    Body->SetMassOverrideInKg(NAME_None,I+1,true);
    Body->SetPhysicsLinearVelocity(FVector(-20*FMath::Sin(Angle),20*FMath::Cos(Angle),0));
    Bodies.Add(Body); Admission.Add(Body);
   }
   Controller=MakeUnique<RuneFieldChaos::FController>(*World->GetPhysicsScene());
   FString Error;
   if (!Controller->Start({1,.2,4,5},FVector(0,0,10000),.5,Admission,Error))
   { Test->AddError(Error); Cleanup(); return true; }
   LastDraw=0; Intervals.Reset(); DrawFrames.Reset(); Dts.Reset(); return false;
  }
  RuneFieldChaos::FOutput Out;
  while (Controller->Pop(Out))
  {
   if (!Out.bValid || !Out.bLedgerValid) { Test->AddError(TEXT("Invalid rendered callback")); Cleanup(); return true; }
   Dts.Add(Out.ActualDtS);
   if (Out.bTerminal)
   {
    const int32 N=Counts[Cell/3];
    Test->TestEqual(TEXT("terminal endpoint body count"),Out.TerminalEndpoint.Count,static_cast<unsigned>(N));
    if (Cell) { Rows+=TEXT(","); }
    Rows+=FString::Printf(TEXT("{\"bodies\":%d,\"render_target_hz\":%d,\"null_rhi\":false,\"manually_stepped\":false,\"render_intervals_s\":["),N,Rates[Cell%3]);
    Append(Intervals); Rows+=TEXT("],\"draw_frame_ids\":[");
    for (int32 I=0;I<DrawFrames.Num();++I) { if (I) { Rows+=TEXT(","); } Rows+=FString::Printf(TEXT("%llu"),static_cast<unsigned long long>(DrawFrames[I])); }
    Rows+=TEXT("],\"render_observation\":\"viewport_end_draw\",\"callback_dt_s\":["); Append(Dts);
    Rows+=TEXT("],\"endpoint_si\":[");
    TArray<double> Endpoint; Endpoint.Reserve(N*6);
    for (unsigned I=0;I<Out.TerminalEndpoint.Count;++I)
    {
     const auto& B=Out.TerminalEndpoint.Bodies[I];
     Endpoint.Append({B.PositionM.X,B.PositionM.Y,B.PositionM.Z,B.VelocityMPerS.X,B.VelocityMPerS.Y,B.VelocityMPerS.Z});
    }
    Append(Endpoint); Rows+=TEXT("]}");
    ClearBodies(); ++Cell;
    if (Cell==9)
    {
     Rows+=TEXT("]");
     const FString Path=FPaths::ProjectSavedDir()/TEXT("Automation/RuneFieldRendered.json");
     Test->TestTrue(TEXT("write observed matrix"),FFileHelper::SaveStringToFile(Rows,*Path,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM));
     Cleanup(); return true;
    }
    Rate->Set(static_cast<float>(Rates[Cell%3]),ECVF_SetByCode); Warmup=Now; return false;
   }
  }
  return false;
 }
private:
 void OnViewportDraw()
 {
  if (!Controller) { return; }
  const double Now=FPlatformTime::Seconds();
  if (DrawFrames.Num() && DrawFrames.Last()==GFrameCounter) { Test->AddError(TEXT("Duplicate viewport draw frame")); return; }
  if (LastDraw>0) { Intervals.Add(Now-LastDraw); }
  DrawFrames.Add(GFrameCounter); LastDraw=Now;
 }
 void Append(const TArray<double>& Values)
 {
  for (int32 I=0;I<Values.Num();++I) { if (I) { Rows+=TEXT(","); } Rows+=FString::Printf(TEXT("%.17g"),Values[I]); }
 }
 void ClearBodies()
 {
  Controller.Reset();
  for (const auto& Ref:Bodies) { if (UStaticMeshComponent* Body=Ref.Get()) { Body->GetOwner()->Destroy(); } }
  Bodies.Reset();
 }
 void Cleanup()
 {
  if (Viewport.IsValid() && DrawHandle.IsValid()) { Viewport->OnEndDraw().Remove(DrawHandle); }
  DrawHandle.Reset(); ClearBodies();
  if (ChangedSolver && World.IsValid() && World->GetPhysicsScene())
  { World->GetPhysicsScene()->GetSolver()->EnableAsyncMode(OldAsyncDt); }
  ChangedSolver=false;
  if (Rate) { Rate->Set(OldRate,ECVF_SetByCode); Rate=nullptr; }
 }
 FAutomationTestBase* Test;
 TWeakObjectPtr<UWorld> World;
 TArray<TWeakObjectPtr<UStaticMeshComponent>> Bodies;
 TUniquePtr<RuneFieldChaos::FController> Controller;
 IConsoleVariable* Rate=nullptr;
 float OldRate=0;
 double Started=0,Warmup=0,LastDraw=0,OldAsyncDt=0;
 bool ChangedSolver=false;
 TWeakObjectPtr<UGameViewportClient> Viewport;
 FDelegateHandle DrawHandle;
 TArray<uint64> DrawFrames;
 int32 Cell=0;
 const int32 Counts[3]={1,8,32},Rates[3]={30,60,120};
 TArray<double> Intervals,Dts;
 FString Rows;
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneFieldRendered,"Game.Runes.FieldChaos.RenderedMatrix",
 EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FRuneFieldRendered::RunTest(const FString&)
{
 ADD_LATENT_AUTOMATION_COMMAND(FRenderedFieldCommand(this));
 return true;
}
#endif
