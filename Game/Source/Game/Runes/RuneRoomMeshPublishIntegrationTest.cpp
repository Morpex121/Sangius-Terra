#include "RunePhysicsTestItem.h"
#include "RuneRoomGeneratedMeshComponent.h"
#include "Materials/Material.h"
#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
namespace
{
using namespace RuneRoomSparseVoxel;
class FIntegrationBackend final : public RuneRoomRenderAdapter::IResources
{
public:
 bool bReady=false,bFailed=false,bRetired=false; uint64 PhysicalTransactionId=0;
 bool Initialize(uint32,uint32,uint64 InPhysicalTransactionId) override { PhysicalTransactionId=InPhysicalTransactionId; return !bFailed; }
 bool Upload(RuneRoomRenderAdapter::EStream,uint32,const void*,uint32) override { return !bFailed; }
 bool Seal() override { return !bFailed; }
 void Poll() override {}
 bool Ready() const override { return bReady; }
 bool Failed() const override { return bFailed; }
 uint32 Outstanding() const override { return 0; }
 void Retire() override { bRetired=true; }
 bool Retired() const override { return bRetired; }
 uint64 NativePhysicalTransactionId() const override { return PhysicalTransactionId; }
};
RuneRoomMeshJobs::FOutput IntegrationMesh(const TSharedRef<FBudget>& B,const TSharedRef<RuneRoomMeshJobs::FRevisionToken>& Token)
{
 FInitialBuilder Builder; FSource S;
 if(Builder.Begin(B,FIntVector(1,1,1),999)!=RuneRoomSparseVoxel::EResult::Ok) return {};
 FCell V; V.bOccupied=true; V.Material=3; V.InteriorFaces=1;
 bool Accepted=false; int32 U=0;
 while(!Accepted) if(Builder.PumpCell(FIntVector::ZeroValue,V,4096,U,Accepted)!=RuneRoomSparseVoxel::EResult::Ok) return {};
 if(Builder.Commit(S)!=RuneRoomSparseVoxel::EResult::Ok) return {};
 auto Mapping=MakeShared<RuneRoomMeshJobs::FMapping>(); Mapping->OriginalRoot=S; Mapping->Sections[3]={true,77};
 RuneRoomMeshJobs::FInput I; I.Snapshot=S; I.Mapping=Mapping; I.Token=Token; I.Generation=Token->Generation; I.Revision=S->Revision();
 I.OriginM=FVector(-.02,.03,.04); I.CellSizeM=FVector(.02,.03,.04);
 RuneRoomMeshJobs::FJob J(B); if(!J.Begin(I) || !J.Dirty(FIntVector::ZeroValue,false)) return {};
 int32 Guard=0;
 while(J.Status()==RuneRoomMeshJobs::EStatus::Running && Guard++<10000) { int32 C; J.Pump(4096,U,C); }
 auto O=J.Output(); while(J.IsCleaning()) { int32 C; J.Pump(4096,U,C); } J.ReleaseRetired(); return O;
}
void Cpu(RuneRoomRenderAdapter::FAdapter& A)
{
 int32 Guard=0;
 while((A.State()==RuneRoomRenderAdapter::EState::Cpu || A.State()==RuneRoomRenderAdapter::EState::Upload) && Guard++<10000)
 { int32 U; A.PumpCpu(4096,U); }
}
void Lifecycle(RuneRoomRenderAdapter::FAdapter& A)
{
 for(int32 N=0;N<32 && !A.AllRetired();++N)
 { A.Retirement(); if(A.NeedsLifecycleRelease()) A.ReleaseRetiredAtLifecycleBoundary(); }
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeshPublishRollback,"Game.Runes.Physics.FullRoom.MeshPublishRollback",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMeshPublishRollback::RunTest(const FString&)
{
 using namespace RuneRoomRenderAdapter;
 auto B=MakeShared<FBudget>(); auto Token=MakeShared<RuneRoomMeshJobs::FRevisionToken>();
 auto Mesh=IntegrationMesh(B,Token); if(!Mesh) return false;
 TArray<UMaterialInterface*> Mats; Mats.Init(UMaterial::GetDefaultMaterial(MD_Surface),SectionSlots);
 FAdapter A(B); auto Backend=MakeShared<FIntegrationBackend,ESPMode::ThreadSafe>();
 auto* Component=NewObject<URuneRoomGeneratedMeshComponent>();
 if(!A.Begin(Mesh,Mats,17,Backend)) return false;
 Cpu(A); A.Poll(); TestFalse(TEXT("no component publication before real ready"),A.CommitIfCurrent(*Component));
 Backend->bReady=true; A.Poll(); TestTrue(TEXT("fenced bundle commit"),A.CommitIfCurrent(*Component));
 auto Prior=A.Published(); TestTrue(TEXT("query exact committed bundle"),Component->QueryBundle()==Prior && A.QueryBundle()==Prior);
 auto Replacement=MakeShared<FIntegrationBackend,ESPMode::ThreadSafe>();
 TestTrue(TEXT("replacement admission"),A.Begin(Mesh,Mats,18,Replacement)); Cpu(A);
 Replacement->bFailed=true; A.Poll(); A.AbortReplacement();
 TestTrue(TEXT("failed candidate preserves visual and query"),Component->QueryBundle()==Prior && A.Published()==Prior);
 Lifecycle(A);
 auto Stale=MakeShared<FIntegrationBackend,ESPMode::ThreadSafe>(); Stale->bReady=true;
 TestTrue(TEXT("stale candidate admission"),A.Begin(Mesh,Mats,19,Stale)); ++Token->Generation; Cpu(A); A.Poll();
 TestFalse(TEXT("stale replacement cannot publish"),A.CommitIfCurrent(*Component));
 TestTrue(TEXT("stale rollback keeps prior pointer"),Component->QueryBundle()==Prior);
 --Token->Generation; Prior.Reset(); A.Cancel(); Lifecycle(A);
 TestTrue(TEXT("explicit lifecycle all retired"),A.AllRetired());
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRenderTransformMaterials,"Game.Runes.Physics.FullRoom.RenderTransformMaterials",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRenderTransformMaterials::RunTest(const FString&)
{
 using namespace RuneRoomRenderAdapter;
 auto B=MakeShared<FBudget>(); auto Token=MakeShared<RuneRoomMeshJobs::FRevisionToken>();
 auto Mesh=IntegrationMesh(B,Token); if(!Mesh) return false;
 TArray<UMaterialInterface*> Mats; Mats.Init(nullptr,SectionSlots); Mats[6]=UMaterial::GetDefaultMaterial(MD_Surface); Mats[7]=Mats[6];
 FAdapter A(B); auto Backend=MakeShared<FIntegrationBackend,ESPMode::ThreadSafe>(); Backend->bReady=true;
 auto* Component=NewObject<URuneRoomGeneratedMeshComponent>(); if(!A.Begin(Mesh,Mats,20,Backend)) return false;
 Cpu(A); A.Poll(); if(!A.CommitIfCurrent(*Component)) return false;
 const FTransform World(FQuat(FVector::UpVector,PI/2),FVector(100,200,300));
 const FVector Start=World.TransformPosition(FVector(-4,4.5,6)),End=World.TransformPosition(FVector(2,4.5,6));
 double T=0; FVector Normal; uint32 Key=0;
 TestTrue(TEXT("local transformed immutable DDA hit"),ARunePhysicsTestItem::TraceGeneratedBundle(A.QueryBundle(),World,Start,End,T,Normal,Key));
 TestTrue(TEXT("recentered SI entry fraction"),FMath::IsNearlyEqual(T,1.0/3,1.e-9));
 TestTrue(TEXT("world hit normal"),Normal.Equals(World.TransformVectorNoScale(FVector(-1,0,0)),1.e-9));
 TestEqual(TEXT("original section material query key"),Key,uint32(77));
 TestTrue(TEXT("surface interior bindings unchanged"),A.Published()->Materials[6]==Mats[6] && A.Published()->Materials[7]==Mats[7]);
 ++Token->Generation;
 TestFalse(TEXT("query revision generation fail closed"),ARunePhysicsTestItem::TraceGeneratedBundle(A.QueryBundle(),World,Start,End,T,Normal,Key));
 --Token->Generation; A.Cancel(); Lifecycle(A); TestTrue(TEXT("transform lifecycle retired"),A.AllRetired());
 return true;
}
#endif
