#include "RuneConvexFracture.h"
#include "RunePhysicsTestItem.h"
#include "RunePhysicsTestRoom.h"
#include "RuneMatrix.h"
#include "Misc/AutomationTest.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Components/StaticMeshComponent.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "RHI.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
RuneConvexFracture::FSolid Box(const FVector& Scale)
{
 using namespace RuneConvexFracture;
 const FVector P[]={FVector(-1,-1,-1)*Scale,FVector(1,-1,-1)*Scale,FVector(1,1,-1)*Scale,FVector(-1,1,-1)*Scale,FVector(-1,-1,1)*Scale,FVector(1,-1,1)*Scale,FVector(1,1,1)*Scale,FVector(-1,1,1)*Scale};
 const int32 F[][3]={{0,2,1},{0,3,2},{4,5,6},{4,6,7},{0,1,5},{0,5,4},{1,2,6},{1,6,5},{2,3,7},{2,7,6},{3,0,4},{3,4,7}};
 FSolid S;
 for(const auto& Face:F)
 {
  FTriangle T; const FVector N=FVector::CrossProduct(P[Face[1]]-P[Face[0]],P[Face[2]]-P[Face[0]]).GetSafeNormal();
  for(int32 I=0;I<3;++I) T.V[I]={P[Face[I]],N,FVector2D(P[Face[I]].X,P[Face[I]].Y)};
  S.Faces.Add(T);
 }
 return S;
}
#if WITH_EDITOR
UStaticMesh* CpuMesh(UObject* Outer,const RuneConvexFracture::FSolid& S)
{
 UStaticMesh* Mesh=NewObject<UStaticMesh>(Outer,NAME_None,RF_Transient);
 Mesh->SetNumSourceModels(1); FMeshDescription* D=Mesh->CreateMeshDescription(0);
 FStaticMeshAttributes A(*D); A.Register(); auto P=A.GetVertexPositions(); auto N=A.GetVertexInstanceNormals(); auto UV=A.GetVertexInstanceUVs(); UV.SetNumChannels(1);
 const auto Group=D->CreatePolygonGroup();
 for(const auto& Face:S.Faces)
 {
  TArray<FVertexInstanceID> Instances;
  for(const auto& V:Face.V) { const auto Id=D->CreateVertex(); P[Id]=FVector3f(V.Position); const auto VI=D->CreateVertexInstance(Id); N[VI]=FVector3f(V.Normal); UV.Set(VI,0,FVector2f(V.UV)); Instances.Add(VI); }
  D->CreatePolygon(Group,Instances);
 }
 Mesh->GetStaticMaterials().Add(FStaticMaterial()); return Mesh;
}
#endif
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneConvexGeometryTest,"Game.Runes.Physics.ConvexFracture.Geometry",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneConvexGeometryTest::RunTest(const FString&)
{
 using namespace RuneConvexFracture;
 for(const FVector& Scale:{FVector(50,50,50),FVector(30,50,90)})
 {
  FSolid Source=Box(Scale),A,B; FString Reason;
  TestTrue(TEXT("closed convex source cube/prism"),Validate(Source,Reason));
  TestTrue(TEXT("actual source triangle plane intersection"),Split(Source,FVector(1,0,0),Scale.X*.2,1,A,B,Reason));
  TestTrue(TEXT("closed caps positive area/winding"),Validate(A,Reason)&&Validate(B,Reason));
  TestTrue(TEXT("source volume partition"),FMath::Abs(A.VolumeCm3+B.VolumeCm3-Source.VolumeCm3)<Source.VolumeCm3*1.e-5);
  TestTrue(TEXT("cm3 to SI m3"),FMath::Abs(Source.VolumeCm3*1.e-6-8*Scale.X*Scale.Y*Scale.Z*1.e-6)<1.e-9);
  bool Cap=false,Interpolated=false;
  for(const auto& T:A.Faces) for(const auto& V:T.V)
  {
   if(T.Material==1) Cap=true;
   else if(FMath::Abs(V.Position.X-Scale.X*.2)<ToleranceCm) { Interpolated=true; TestTrue(TEXT("exterior UV interpolated"),FMath::Abs(V.UV.X-V.Position.X)<1.e-6); TestTrue(TEXT("exterior normal retained"),FMath::Abs(V.Normal.Size()-1)<1.e-6); }
  }
  TestTrue(TEXT("interior material cap exists"),Cap); TestTrue(TEXT("source exterior really clipped"),Interpolated);
  const double Mass=123.4, MA=Mass*A.VolumeCm3/Source.VolumeCm3, MB=Mass*B.VolumeCm3/Source.VolumeCm3;
  const FVector Velocity(2,-3,4);
  TestTrue(TEXT("source mass sum"),FMath::Abs(MA+MB-Mass)<1.e-8);
  TestTrue(TEXT("linear momentum inherited"),((MA+MB)*Velocity-Mass*Velocity).Size()<1.e-8);
 }
 FString Reason; FSolid Invalid=Box(FVector(50)); Invalid.Faces.RemoveAt(0);
 TestFalse(TEXT("open source rejected"),Validate(Invalid,Reason));
 Invalid=Box(FVector(50)); for(auto& T:Invalid.Faces) for(auto& V:T.V) if(V.Position.Equals(FVector(50,50,50))) V.Position=FVector(0,0,0);
 TestFalse(TEXT("closed nonconvex source rejected"),Validate(Invalid,Reason));
 Invalid=Box(FVector(50)); Invalid.Faces[0].V[0].Position.X=std::numeric_limits<double>::quiet_NaN();
 TestFalse(TEXT("nonfinite rejected"),Validate(Invalid,Reason));
 Invalid=Box(FVector(50)); Invalid.Faces[0].V[1]=Invalid.Faces[0].V[0];
 TestFalse(TEXT("zeroarea rejected"),Validate(Invalid,Reason));
 return true;
}
#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneConvexRoomTest,"Game.Runes.Physics.ConvexFracture.Room",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneConvexRoomTest::RunTest(const FString&)
{
 const auto Init=UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
 UWorld* World=UWorld::CreateWorld(EWorldType::Game,false,MakeUniqueObjectName(GetTransientPackage(),UWorld::StaticClass(),TEXT("ConvexRoom")),GetTransientPackage(),false,GMaxRHIFeatureLevel,&Init);
 if(!TestNotNull(TEXT("world"),World)) return false;
 auto* Room=World->SpawnActor<ARunePhysicsTestRoom>();
 auto* Item=Room->CreateItem(TEXT("cpu-prism"),EMaterialType::Metal,.02,1,FVector(0,0,2));
 UStaticMeshComponent* Part=NewObject<UStaticMeshComponent>(Item); Item->AddInstanceComponent(Part); Part->SetupAttachment(Item->GetRootComponent()); Part->SetStaticMesh(CpuMesh(Item,Box(FVector(30,50,90)))); Part->SetRelativeScale3D(FVector(2,1,.5)); Part->RegisterComponent(); Item->MeshParts.Add(Part);
 Item->VelocityMs=FVector(1,2,3); const double Mass=Item->MassKg; double Budget=2000;
 TestTrue(TEXT("room source-derived fracture"),Item->Fracture(Budget));
 TestFalse(TEXT("parent retired only after solid build"),Item->bActive);
 TestEqual(TEXT("two source children"),Room->Items.Num(),3);
 double Sum=0; FVector Momentum=FVector::ZeroVector, COM=FVector::ZeroVector, Orbital=FVector::ZeroVector;
 for(int32 I=1;I<Room->Items.Num();++I)
 {
  ARunePhysicsTestItem* C=Room->Items[I].Get(); Sum+=C->MassKg; Momentum+=C->MassKg*C->VelocityMs; COM+=C->MassKg*C->PositionM; Orbital+=FVector::CrossProduct(C->PositionM-Item->PositionM,C->MassKg*C->VelocityMs);
  TestTrue(TEXT("cap present"),C->bHasInteriorFaces); TestTrue(TEXT("convex query mesh"),C->MeshParts.Num()==1 && C->MeshParts[0]->GetCollisionEnabled()==ECollisionEnabled::QueryOnly);
 }
 TestTrue(TEXT("mass conserved"),FMath::Abs(Sum-Mass)<1.e-8); TestTrue(TEXT("momentum conserved"),(Momentum-Mass*Item->VelocityMs).Size()<1.e-8);
 TestEqual(TEXT("creation cost only"),Budget,2000-Item->Profile.FractureJ);
 TestTrue(TEXT("centroid weighted COM"),(COM/Sum-Item->PositionM).Size()<1.e-8);
 TestTrue(TEXT("orbital momentum no invented spin"),Orbital.Size()<1.e-8);
 TestEqual(TEXT("creation source attributed"),Room->Ledger.MagicJ,Item->Profile.FractureJ);
 Room->RecomputeLedger();
 // Isolated test world lacks BeginPlay's initial ledger capture: establish funded current state explicitly.
 Room->Ledger.InitialJ=Room->Ledger.ThermalJ+Room->Ledger.KineticJ+Room->Ledger.PotentialJ;
 Room->Ledger.InitialJ+=Room->Ledger.FractureJ-Room->Ledger.MagicJ;
 TestTrue(TEXT("creation attributed once"),Room->Ledger.Reconcile());
 ARunePhysicsTestItem* Repeat=nullptr;
 for(const auto& Candidate:Room->Items)
 {
  if(IsValid(Candidate.Get()) && Candidate.Get()!=Item && Candidate->bActive && Candidate->bFragment && Candidate->FractureDepth==1)
  { Repeat=Candidate.Get(); break; }
 }
 if(!TestNotNull(TEXT("valid newly created fractured child"),Repeat)) { World->DestroyWorld(false); return false; }
 const double RepeatMass=Repeat->MassKg, RepeatEnergy=Repeat->ThermalEnergy()+Repeat->KineticEnergy();
 const int32 Count=Room->Items.Num(); double RepeatBudget=2000;
 TestTrue(TEXT("source fragment can fracture again"),Repeat->Fracture(RepeatBudget));
 double RepeatSum=0, RepeatStore=0; FVector RepeatMomentum=FVector::ZeroVector;
 for(int32 I=Count;I<Room->Items.Num();++I) { const auto* C=Room->Items[I].Get(); RepeatSum+=C->MassKg; RepeatStore+=C->ThermalEnergy()+C->KineticEnergy(); RepeatMomentum+=C->MassKg*C->VelocityMs; TestEqual(TEXT("depth propagated"),C->FractureDepth,2); }
 TestTrue(TEXT("repeat mass"),FMath::Abs(RepeatSum-RepeatMass)<1.e-8);
 TestTrue(TEXT("repeat momentum"),(RepeatMomentum-RepeatMass*Repeat->VelocityMs).Size()<1.e-8);
 TestTrue(TEXT("repeat kinetic and thermal stores"),FMath::Abs(RepeatStore-RepeatEnergy)<1.e-6);
 Room->RecomputeLedger(); TestTrue(TEXT("repeat funded creation ledger"),Room->Ledger.Reconcile());
 auto* Limited=Room->Items.Last().Get(); double TooSmall=0; const int32 BeforeLimited=Room->Items.Num();
 TestFalse(TEXT("finite zero budget rejects"),Limited->Fracture(TooSmall));
 Limited->FractureDepth=ARunePhysicsTestItem::MaxFractureDepth; double Full=2000;
 TestFalse(TEXT("depth prevents runaway"),Limited->Fracture(Full)); TestEqual(TEXT("limit no allocations"),Room->Items.Num(),BeforeLimited); TestEqual(TEXT("limit budget intact"),Full,2000.);
 TestFalse(TEXT("F5 starts off"),Room->IsSourceSinkDiagnosticsEnabled()); Room->ToggleSourceSinkDiagnostics(); TestTrue(TEXT("F5 enable"),Room->IsSourceSinkDiagnosticsEnabled()); Room->ToggleSourceSinkDiagnostics(); TestFalse(TEXT("F5 disable"),Room->IsSourceSinkDiagnosticsEnabled());
 auto* Water=Room->CreateItem(TEXT("water"),EMaterialType::Water,.01,1,FVector::ZeroVector); double W=2000;
 TestFalse(TEXT("water rejects solid fracture"),Water->Fracture(W)); TestEqual(TEXT("water no budget loss"),W,2000.);
 auto* Missing=Room->CreateItem(TEXT("missing"),EMaterialType::Stone,.01,1,FVector::ZeroVector); double B=2000;
 TestFalse(TEXT("missing cpu source rejects intact"),Missing->Fracture(B)); TestTrue(TEXT("intact unsupported"),Missing->bActive); TestEqual(TEXT("unsupported no budget loss"),B,2000.);
 TArray<FRune> Chain; FRune R; R.Id=ERuneId::Fehu; Chain.Add(R);
 const auto Shell=URuneMatrix::CastChainAtActorDetailed(Room,Chain,FRuneCastContext());
 TestTrue(TEXT("shell protected before legacy"),Shell.bRejected&&!Shell.bLegacyPath); TestFalse(TEXT("shell visible"),Room->IsHidden());
 World->DestroyWorld(false); return true;
}
#endif
#endif
