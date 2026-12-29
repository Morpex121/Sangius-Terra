#include "RuneRoomSourceMoments.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomStagedMoments,
 "Game.Runes.Physics.FullRoom.StagedSourceMoments",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomStagedMoments::RunTest(const FString&)
{
 using namespace RuneRoomSparseVoxel;
 auto Budget=MakeShared<FBudget>(); FSource Source;
 if(!TestTrue(TEXT("empty snapshot"),FSnapshot::Create(Budget,FIntVector(3,2,1),901,Source)==EResult::Ok)) return false;
 FEdit Edit; TestTrue(TEXT("edit admission"),Edit.Begin(Source)==EResult::Ok);
 TestTrue(TEXT("first section cell"),Edit.Set(FIntVector(0,0,0),{true,7,0})==EResult::Ok);
 TestTrue(TEXT("asymmetric second cell"),Edit.Set(FIntVector(2,1,0),{true,7,0})==EResult::Ok);
 TestTrue(TEXT("immutable commit"),Edit.Commit(Source)==EResult::Ok);
 RuneRoomSourceMaterial::FRegistry Mapping; FString Error;
 TestTrue(TEXT("mapping admission"),Mapping.Begin(TEXT("fixture"),EMaterialType::Stone,Error));
 TestTrue(TEXT("exact section"),Mapping.DeclareSection(7,Error));
 RuneRoomSourceMoments::FJob Job;
 TestTrue(TEXT("stage admission"),Job.Begin(Source,Mapping,FVector3d(5,-3,2),FVector3d(.2,.3,.4)));
 const uint64 Bytes=Budget->Used(EPool::Voxel);
 for(int32 I=0;I<7;++I)
 {
  int32 Used=-1; TestTrue(TEXT("bounded pump"),Job.Pump(128,Used));
  TestEqual(TEXT("one charged cell or finalize"),Used,128);
  TestEqual(TEXT("no new voxel reservations"),Budget->Used(EPool::Voxel),Bytes);
  TestEqual(TEXT("no early publication"),Job.Ready(),I==6);
 }
 RuneRoomRigidBody::FMoments Direct; RuneRoomRigidBody::FMassProperties Expected;
 RuneRoomRigidBody::EFailure Failure;
 TestTrue(TEXT("direct first"),RuneRoomRigidBody::AccumulateCell(FVector3d(5,-3,2),FVector3d(.2,.3,.4),2600,Direct,Failure));
 TestTrue(TEXT("direct second"),RuneRoomRigidBody::AccumulateCell(FVector3d(5.4,-2.7,2),FVector3d(.2,.3,.4),2600,Direct,Failure));
 TestTrue(TEXT("direct final"),RuneRoomRigidBody::FinalizeMass(Direct,Expected,Failure));
 TestTrue(TEXT("exact mass"),FMath::Abs(Job.Mass().MassKg-Expected.MassKg)<1.e-10);
 TestTrue(TEXT("COM frame"),(Job.Mass().COMLocalM-Expected.COMLocalM).Size()<1.e-12);
 TestTrue(TEXT("retained offdiagonal"),FMath::Abs(Job.Mass().BodyInertia.XY-Expected.BodyInertia.XY)<1.e-12 && Job.Mass().BodyInertia.XY!=0);
 RuneRoomSourceMaterial::FRegistry Missing;
 TestTrue(TEXT("missing mapping admission"),Missing.Begin(TEXT("fixture"),EMaterialType::Stone,Error));
 TestTrue(TEXT("missing section stage admission"),Job.Begin(Source,Missing,FVector3d::ZeroVector,FVector3d::OneVector));
 int32 Used=0; TestFalse(TEXT("unresolved density fails closed"),Job.Pump(128,Used));
 TestTrue(TEXT("failed not ready"),Job.Failed() && !Job.Ready());
 TestEqual(TEXT("unpublished mass reset"),Job.Mass().MassKg,0.0);
 TestFalse(TEXT("invalid size admission"),Job.Begin(Source,Mapping,FVector3d::ZeroVector,FVector3d(0,1,1)));
 return true;
}
#endif
