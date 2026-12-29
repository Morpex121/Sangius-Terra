#include "RuneRoomContact.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
 bool BoxAt(const FVector3d& Center,const FVector3d& Half,const FQuat4d& Q,RuneRoomContact::FWorldBox& Out)
 { RuneRoomContact::FBox B; B.Center=Center; B.Half=Half; B.Q=Q; RuneRoomRigidBody::FState S; RuneRoomContact::EFailure F; return RuneRoomContact::WorldBox(B,S,Out,F); }
 bool Certified(const RuneRoomContact::FShape&,void*,int32& Remaining) { --Remaining; return Remaining>=0; }
 bool Overdraw(const RuneRoomContact::FShape&,void*,int32& Remaining) { Remaining=-1; return true; }
 bool Body(RuneRoomContact::FBodyView& B,uint64 Key)
 {
  B=RuneRoomContact::FBodyView{}; B.Key={1,Key,1}; B.Shape.Owner=B.Key; B.Shape.Revision=1; B.Shape.MaterialToken=1; B.Shape.Certificate=1;
  B.Shape.MinimumCellM=1; B.Shape.BoxCount=1; B.Shape.Mode=RuneRoomContact::EShapeMode::ExactOccupiedBoxes; B.Shape.Boxes[0].Half=FVector3d(0.5,0.5,0.5); B.SpecificHeat=1;
  RuneRoomRigidBody::FMoments M; RuneRoomRigidBody::EFailure F;
  return RuneRoomRigidBody::AccumulateCell(FVector3d::ZeroVector,FVector3d(1,1,1),1,M,F)&&RuneRoomRigidBody::FinalizeMass(M,B.Rigid.Mass,F);
 }
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneContactGeometry,"Game.Runes.Physics.FullRoom.Contact.Geometry",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneContactGeometry::RunTest(const FString&)
{
 using namespace RuneRoomContact; FWorldBox A,B; EFailure F; RuneRoomContact::FGeometry G; FWork W;
 if(!TestTrue(TEXT("A prerequisite"),BoxAt(FVector3d::ZeroVector,FVector3d(1,1,1),FQuat4d::Identity,A))||!TestTrue(TEXT("B prerequisite"),BoxAt(FVector3d(1.5,0,0),FVector3d(1,1,1),FQuat4d::Identity,B))) { return false; }
 if(!TestTrue(TEXT("face SAT"),Intersect(A,B,G,W,F))) { return false; }
 TestEqual(TEXT("face four points"),G.Count,4); TestTrue(TEXT("normal A to B"),G.Normal==FVector3d(1,0,0)); TestEqual(TEXT("all axes counted"),W.AxisTests,15);
 FWorldBox RotA,RotB; if(!TestTrue(TEXT("rotated face A"),BoxAt(FVector3d::ZeroVector,FVector3d(1,1,1),FQuat4d::Identity,RotA))||!TestTrue(TEXT("rotated face B"),BoxAt(FVector3d(0,0,1.5),FVector3d(1,1,1),FQuat4d(FVector3d(0,0,1),PI/4),RotB))) { return false; }
 TestTrue(TEXT("rotated octagon reduced"),Intersect(RotA,RotB,G,W,F)); TestEqual(TEXT("rotated support count"),G.Count,4); for(int32 I=0;I<G.Count;++I) { TestEqual(TEXT("rotated overlap depth"),G.Points[I].Depth,0.5); TestEqual(TEXT("rotated overlap common midpoint"),G.Points[I].Position.Z,0.75); }
 RotB.Center.Z=2; TestTrue(TEXT("exact rotated touch"),Intersect(RotA,RotB,G,W,F)); TestEqual(TEXT("exact touch support count"),G.Count,4); for(int32 I=0;I<G.Count;++I) { TestEqual(TEXT("exact touch depth"),G.Points[I].Depth,0.0); TestEqual(TEXT("touch witness lies on shared z plane"),G.Points[I].Position.Z,1.0); }
 B.Center.X=3; TestTrue(TEXT("separation"),Intersect(A,B,G,W,F)); TestEqual(TEXT("no false contact"),G.Count,0);
 B.Center=A.Center; TestTrue(TEXT("coincident centers"),Intersect(A,B,G,W,F)); TestTrue(TEXT("fixed axis tie"),G.Normal==FVector3d(1,0,0));
 FWorldBox BarA,BarB;
 if(!TestTrue(TEXT("long bar prerequisite"),BoxAt(FVector3d::ZeroVector,FVector3d(5,0.1,0.1),FQuat4d(FVector3d(0,0,1),PI/4),BarA))) { return false; }
 BarB=BarA; BarB.Center=FVector3d(-0.3,0.3,0);
 TestTrue(TEXT("bar SAT rejects radius false positive"),Intersect(BarA,BarB,G,W,F)); TestEqual(TEXT("bar gap"),G.Count,0);
 if(!TestTrue(TEXT("near parallel prerequisite"),BoxAt(FVector3d(1.5,0,0),FVector3d(1,1,1),FQuat4d(FVector3d(0,0,1),1.e-12),B))) { return false; }
 const int32 BeforeNear=W.AxisTests; const RuneRoomContact::FGeometry BeforeGeometry=G;
 const bool NearAccepted=Intersect(A,B,G,W,F);
 TestTrue(TEXT("near parallel bounded acceptance or accuracy rejection"),NearAccepted?(G.Count>0&&G.Count<=4):F==EFailure::Accuracy);
 if(!NearAccepted) { TestEqual(TEXT("near parallel work rollback"),W.AxisTests,BeforeNear); TestEqual(TEXT("near parallel geometry rollback"),G.Count,BeforeGeometry.Count); }
 const FVector3d EdgeAxis=FVector3d(-0.8173638045254676,-0.3168154233287055,0.8416334427131709).GetSafeNormal();
 if(!TestTrue(TEXT("edge A prerequisite"),BoxAt(FVector3d::ZeroVector,FVector3d(1,0.2,0.2),FQuat4d::Identity,A))||!TestTrue(TEXT("edge B prerequisite"),BoxAt(FVector3d(-0.9026227774093816,-0.4244431365138803,0.4488431855315471),FVector3d(1,0.2,0.2),FQuat4d(EdgeAxis,1.718787656074578),B))) { return false; }
 if(!TestTrue(TEXT("edge SAT"),Intersect(A,B,G,W,F))) { return false; }
 TestTrue(TEXT("edge selected"),G.Edge); TestEqual(TEXT("edge one point"),G.Count,1); TestTrue(TEXT("edge depth independent oracle"),FMath::Abs(G.Points[0].Depth-0.22346283726409316)<1.e-12);
 const FQuat4d Rotate(FVector3d(0,0,1),0.4); FWorldBox RA=A,RB=B;
 RA.Center=Rotate.RotateVector(A.Center); RB.Center=Rotate.RotateVector(B.Center);
 for(int32 I=0;I<3;++I) { RA.Axis[I]=Rotate.RotateVector(A.Axis[I]); RB.Axis[I]=Rotate.RotateVector(B.Axis[I]); }
 RuneRoomContact::FGeometry Rotated; TestTrue(TEXT("edge covariance"),Intersect(RA,RB,Rotated,W,F)); TestTrue(TEXT("edge normal covariance"),(Rotated.Normal-Rotate.RotateVector(G.Normal)).Size()<1.e-12); TestTrue(TEXT("edge point covariance"),(Rotated.Points[0].Position-Rotate.RotateVector(G.Points[0].Position)).Size()<1.e-12);
 G.Count=77; W.AxisTests=123; B.Half.X=0;
 TestFalse(TEXT("zero half rejects"),Intersect(A,B,G,W,F)); TestEqual(TEXT("geometry rollback"),G.Count,77); TestEqual(TEXT("work rollback"),W.AxisTests,123);
 B=A; B.Center.X=std::numeric_limits<double>::quiet_NaN(); TestFalse(TEXT("nan rejects"),Intersect(A,B,G,W,F)); TestEqual(TEXT("nan rollback"),G.Count,77);
 RuneRoomContact::FBox Local; Local.Half=FVector3d(1,1,1); Local.Q.W=2; RuneRoomRigidBody::FState State; B.Center=FVector3d(9,8,7);
 TestFalse(TEXT("invalid q rejects"),WorldBox(Local,State,B,F)); TestTrue(TEXT("world box rollback"),B.Center==FVector3d(9,8,7));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneContactShell,"Game.Runes.Physics.FullRoom.Contact.Shell",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneContactShell::RunTest(const FString&)
{
 using namespace RuneRoomContact; FWorldBox B; RuneRoomContact::FGeometry G; FWork W; EFailure F;
 for(int32 Axis=0;Axis<3;++Axis)
 {
  for(int32 Sign=-1;Sign<=1;Sign+=2)
  {
   FVector3d N=FVector3d::ZeroVector; N[Axis]=Sign; RuneRoomContact::FPlane P; P.Inward=N; P.Offset=0;
   if(!TestTrue(TEXT("shell prerequisite"),BoxAt(N*0.75,FVector3d(1,1,1),FQuat4d::Identity,B))) { return false; }
   if(!TestTrue(TEXT("six plane face"),PlaneContact(B,P,G,W,F))) { return false; }
   TestEqual(TEXT("plane four"),G.Count,4); TestTrue(TEXT("body toward shell"),G.Normal==-N);
   for(int32 I=0;I<G.Count;++I) { TestEqual(TEXT("full extent depth"),G.Points[I].Depth,0.25); }
   B.Center=N*2; TestTrue(TEXT("inside room clear"),PlaneContact(B,P,G,W,F)); TestEqual(TEXT("clear no contact"),G.Count,0);
   B.Center=-N*2; G.Count=55; const int32 Before=W.Candidates;
   TestTrue(TEXT("deep whole body support reduction"),PlaneContact(B,P,G,W,F)); TestEqual(TEXT("deep support count"),G.Count,4); TestTrue(TEXT("deep work charged"),W.Candidates>Before);
  }
 }
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneContactPreparation,"Game.Runes.Physics.FullRoom.Contact.Preparation",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneContactPreparation::RunTest(const FString&)
{
 using namespace RuneRoomContact;
 TUniquePtr<FScratch> S=MakeUnique<FScratch>(); TUniquePtr<FBodyView[]> B(new FBodyView[MaxBodies]); EFailure F; FWork W; int32 Pairs=-1;
 for(int32 I=0;I<MaxBodies;++I) { if(!TestTrue(TEXT("mass prerequisite"),Body(B[I],uint64(I+1)))) { return false; } }
 W.Pairs=99;
 TestFalse(TEXT("128 coincident overflow"),Prepare(B.Get(),MaxBodies,Certified,nullptr,*S,Pairs,W,F)); TestTrue(TEXT("precise pair overflow"),F==EFailure::PairOverflow); TestEqual(TEXT("pair output rollback"),Pairs,-1); TestEqual(TEXT("work output rollback"),W.Pairs,99);
 TestTrue(TEXT("two coincident"),Prepare(B.Get(),2,Certified,nullptr,*S,Pairs,W,F)); TestEqual(TEXT("single pair"),Pairs,1); TestEqual(TEXT("query charges"),W.QueryUnits,2);
 const RuneRoomContact::FKey First=B[S->Pairs[0].A].Key; const RuneRoomContact::FKey Second=B[S->Pairs[0].B].Key; Swap(B[0],B[1]);
 TestTrue(TEXT("permuted preparation"),Prepare(B.Get(),2,Certified,nullptr,*S,Pairs,W,F)); TestTrue(TEXT("stable canonical tuple"),B[S->Pairs[0].A].Key==First&&B[S->Pairs[0].B].Key==Second);
 B[1].Rigid.State.COMWorldM=FVector3d(3,0,0); TestTrue(TEXT("separate bounds"),Prepare(B.Get(),2,Certified,nullptr,*S,Pairs,W,F)); TestEqual(TEXT("separate pairs"),Pairs,0);
 Pairs=73; W.Pairs=91; B[0].Shape.Mode=EShapeMode::CoverRequiresSupport;
 TestFalse(TEXT("stone cover never solid"),Prepare(B.Get(),1,Certified,nullptr,*S,Pairs,W,F)); TestTrue(TEXT("shape readiness failure"),F==EFailure::ShapeNotReady); TestEqual(TEXT("cover rollback"),Pairs,73);
 B[0].Shape.Mode=EShapeMode::DeclaredWaterCuboid; TestTrue(TEXT("declared water cuboid"),Prepare(B.Get(),1,Certified,nullptr,*S,Pairs,W,F));
 B[0].Shape.BoxCount=2; TestFalse(TEXT("water exactly one box"),Prepare(B.Get(),1,Certified,nullptr,*S,Pairs,W,F)); B[0].Shape.BoxCount=1;
 Pairs=73; W.Pairs=91; TestFalse(TEXT("query overdraw"),Prepare(B.Get(),1,Overdraw,nullptr,*S,Pairs,W,F)); TestTrue(TEXT("query failure"),F==EFailure::QueryWorkOverflow); TestEqual(TEXT("query pair rollback"),Pairs,73); TestEqual(TEXT("query work rollback"),W.Pairs,91);
 B[0].Shape.Owner.Root=999; TestFalse(TEXT("source token mismatch"),Prepare(B.Get(),1,Certified,nullptr,*S,Pairs,W,F)); TestTrue(TEXT("source failure"),F==EFailure::SourceMismatch);
 TestFalse(TEXT("body cap"),Prepare(B.Get(),129,Certified,nullptr,*S,Pairs,W,F)); TestTrue(TEXT("capacity failure"),F==EFailure::Capacity);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneContactTensorMass,"Game.Runes.Physics.FullRoom.Contact.TensorMass",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneContactTensorMass::RunTest(const FString&)
{
 using namespace RuneRoomContact; FBodyView B; EFailure F; double K=-1;
 if(!TestTrue(TEXT("body prerequisite"),Body(B,1))) { return false; }
 TestTrue(TEXT("center inverse mass"),EffectiveMass(B.Rigid,nullptr,FVector3d::ZeroVector,FVector3d(1,0,0),K,F)); TestEqual(TEXT("center analytic"),K,1.0);
 TestTrue(TEXT("offcenter inverse mass"),EffectiveMass(B.Rigid,nullptr,FVector3d(0,1,0),FVector3d(1,0,0),K,F)); TestTrue(TEXT("cube leverarm analytic"),FMath::Abs(K-7)<1.e-12);
 B.Rigid.Mass.BodyInertia={2,3,4,1,0,0};
 TestTrue(TEXT("full coupled tensor"),EffectiveMass(B.Rigid,nullptr,FVector3d(0,0,1),FVector3d(1,0,0),K,F)); TestTrue(TEXT("offdiagonal oracle"),FMath::Abs(K-1.4)<1.e-12);
 RuneRoomRigidBody::FState RotState=B.Rigid.State; RotState.QBodyToWorld=FQuat4d(FVector3d(0,0,1),UE_DOUBLE_PI/2); B.Rigid.State=RotState;
 TestTrue(TEXT("two body rotated tensor"),EffectiveMass(B.Rigid,&B.Rigid,FVector3d(0,0,1),FVector3d(1,0,0),K,F)); // Rz(pi/2) maps world Y to body X: inverse XX=3/(2*3-1)=0.6.
 // Each body contributes inverse mass 1 plus angular response 0.6.
 TestTrue(TEXT("rotated tensor oracle"),FMath::Abs(K-3.2)<1.e-12);
 B.Rigid.Mass.BodyInertia.ZZ=0; K=97; TestFalse(TEXT("singular tensor"),EffectiveMass(B.Rigid,nullptr,FVector3d::ZeroVector,FVector3d(1,0,0),K,F)); TestEqual(TEXT("tensor rollback"),K,97.0);
 return true;
}
namespace
{
 void RoomPlanes(RuneRoomContact::FPlane* P)
 {
  for(int32 Axis=0;Axis<3;++Axis)
  {
   P[2*Axis].Inward=FVector3d::ZeroVector; P[2*Axis].Inward[Axis]=1; P[2*Axis].Offset=-100;
   P[2*Axis+1].Inward=-P[2*Axis].Inward; P[2*Axis+1].Offset=-100;
  }
 }
 bool CornerFloor(RuneRoomContact::FBodyView& B,RuneRoomContact::FPlane* P,FVector3d& Contact)
 {
  RoomPlanes(P); B.Shape.Boxes[0].Q=FQuat4d(FVector3d(1,2,3).GetSafeNormal(),0.7);
  RuneRoomContact::FWorldBox W; RuneRoomContact::EFailure F;
  if(!RuneRoomContact::WorldBox(B.Shape.Boxes[0],B.Rigid.State,W,F)) { return false; }
  double Min=TNumericLimits<double>::Max();
  for(int32 Bits=0;Bits<8;++Bits)
  {
   FVector3d C=W.Center;
   for(int32 Axis=0;Axis<3;++Axis) { C+=W.Axis[Axis]*W.Half[Axis]*((Bits&(1<<Axis))?1.0:-1.0); }
   if(C.Z<Min) { Min=C.Z; Contact=C; }
  }
  P[4].Offset=Min; return true;
 }
 struct FLateVerifier { int32 Calls=0,FailAt=0; };
 bool LateVerify(const RuneRoomContact::FShape&,void* Context,int32& Remaining)
 { --Remaining; FLateVerifier& V=*static_cast<FLateVerifier*>(Context); return ++V.Calls!=V.FailAt; }
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneContactStagedImpulse,"Game.Runes.Physics.FullRoom.Contact.StagedImpulse",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneContactStagedImpulse::RunTest(const FString&)
{
 using namespace RuneRoomContact;
 TUniquePtr<FScratch> S=MakeUnique<FScratch>(); TUniquePtr<FResult> Out=MakeUnique<FResult>(); FBodyView B; RuneRoomContact::FPlane Planes[6]; FVector3d Point; EFailure F; FSettings Settings;
 for(int32 Elastic=0;Elastic<=1;++Elastic)
 {
  if(!TestTrue(TEXT("corner body prerequisite"),Body(B,1))||!TestTrue(TEXT("corner plane prerequisite"),CornerFloor(B,Planes,Point))) { return false; }
  B.Restitution=Elastic; B.Rigid.State.VelocityMs=FVector3d(0,0,-1);
  double K; if(!TestTrue(TEXT("analytic k prerequisite"),EffectiveMass(B.Rigid,nullptr,Point,FVector3d(0,0,1),K,F))) { return false; }
  const double J=(1.0+Elastic)/K;
  if(!TestTrue(TEXT("corner staged restitution"),Stage(&B,1,Planes,Settings,Certified,nullptr,*S,*Out,F))) { return false; }
  TestEqual(TEXT("eight fixed iterations"),Out->Work.Iterations,8); TestEqual(TEXT("one corner constraint"),Out->Work.Contacts,1);
  TestTrue(TEXT("velocity analytic"),(Out->States[0].VelocityMs-FVector3d(0,0,-1+J)).Size()<1.e-12);
  TestTrue(TEXT("generated spin analytic"),(Out->States[0].AngularMomentumWorld-FVector3d::CrossProduct(Point,FVector3d(0,0,J))).Size()<1.e-12);
  TestTrue(TEXT("shell momentum opposite"),(Out->ShellImpulse-FVector3d(0,0,-J)).Size()<1.e-12);
  TestTrue(TEXT("shell angular opposite"),(Out->ShellAngularImpulse+Out->States[0].AngularMomentumWorld).Size()<1.e-12);
  const double Loss=(1.0-Elastic*Elastic)/(2*K);
  TestTrue(TEXT("independent loss oracle"),FMath::Abs(Out->HeatJ[0]-Loss)<1.e-12); TestTrue(TEXT("P conservation"),Out->Work.MomentumResidual<1.e-12); TestTrue(TEXT("L conservation"),Out->Work.AngularResidual<1.e-12);
  TestTrue(TEXT("input unchanged"),B.Rigid.State.VelocityMs==FVector3d(0,0,-1)&&B.Rigid.State.AngularMomentumWorld==FVector3d::ZeroVector);
 }
 if(!TestTrue(TEXT("friction body prerequisite"),Body(B,1))||!TestTrue(TEXT("friction floor prerequisite"),CornerFloor(B,Planes,Point))) { return false; }
 B.Friction=0.5; B.Rigid.State.VelocityMs=FVector3d(1,0,-1); B.Rigid.State.AngularMomentumWorld=FVector3d(0.01,-0.02,0.03);
 Out->Count=79; Out->HeatJ[0]=87;
 const bool FrictionAccepted=Stage(&B,1,Planes,Settings,Certified,nullptr,*S,*Out,F);
 TestTrue(TEXT("friction converged or fails accuracy without projection"),FrictionAccepted||F==EFailure::Accuracy);
 if(FrictionAccepted)
 {
  TestTrue(TEXT("coupled disk audit"),Out->Work.MaxFrictionDiskResidual<=1.e-12);
  TestTrue(TEXT("friction passive"),Out->Work.ImpulseEnergyDeltaJ<=0.01&&Out->HeatJ[0]>=0); TestTrue(TEXT("friction angular audit"),Out->Work.AngularResidual<1.e-10);
 }
 else { TestEqual(TEXT("spinning friction count rollback"),Out->Count,79); TestEqual(TEXT("spinning friction heat rollback"),Out->HeatJ[0],87.0); }
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneContactStagedRollback,"Game.Runes.Physics.FullRoom.Contact.StagedRollback",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneContactStagedRollback::RunTest(const FString&)
{
 using namespace RuneRoomContact; TUniquePtr<FScratch> S=MakeUnique<FScratch>(); TUniquePtr<FResult> Out=MakeUnique<FResult>();
 FBodyView B; RuneRoomContact::FPlane Planes[6]; FSettings Settings; EFailure F; FVector3d Point;
 if(!TestTrue(TEXT("rollback body prerequisite"),Body(B,1))||!TestTrue(TEXT("rollback floor prerequisite"),CornerFloor(B,Planes,Point))) { return false; }
 Out->Count=77; Out->HeatJ[0]=91; Out->ShellImpulse=FVector3d(3,4,5); Out->Work.Iterations=29;
 B.Rigid.State.VelocityMs=FVector3d(0,0,-1); FLateVerifier V; V.FailAt=2;
 TestFalse(TEXT("late source conflict"),Stage(&B,1,Planes,Settings,LateVerify,&V,*S,*Out,F)); TestTrue(TEXT("late source reason"),F==EFailure::SourceMismatch);
 TestEqual(TEXT("late count rollback"),Out->Count,77); TestEqual(TEXT("late heat rollback"),Out->HeatJ[0],91.0); TestEqual(TEXT("late work rollback"),Out->Work.Iterations,29); TestTrue(TEXT("late shell rollback"),Out->ShellImpulse==FVector3d(3,4,5));
 B.Rigid.State.VelocityMs=FVector3d(100,0,0); TestFalse(TEXT("unsafe temporal reject"),Stage(&B,1,Planes,Settings,Certified,nullptr,*S,*Out,F)); TestTrue(TEXT("temporal reason"),F==EFailure::TemporalResolution); TestEqual(TEXT("temporal rollback"),Out->Count,77);
 B.Rigid.State.VelocityMs=FVector3d::ZeroVector; Planes[4].Offset+=0.0001; Settings.CorrectPositions=true; Settings.Gravity=FVector3d(0,0,-9.81);
 TestFalse(TEXT("positive correction no funding"),Stage(&B,1,Planes,Settings,Certified,nullptr,*S,*Out,F)); TestTrue(TEXT("unfunded reason"),F==EFailure::UnfundedCorrection); TestEqual(TEXT("unfunded heat rollback"),Out->HeatJ[0],91.0);
 Settings.CorrectionReservationJ=0.01;
 if(!TestTrue(TEXT("independently funded floor correction"),Stage(&B,1,Planes,Settings,Certified,nullptr,*S,*Out,F))) { return false; }
 TestTrue(TEXT("measured positive work"),Out->Work.CorrectionWorkJ>0.00098&&Out->Work.CorrectionWorkJ<0.001); TestEqual(TEXT("no cooling"),Out->HeatJ[0],0.0); TestTrue(TEXT("bounded travel"),Out->Work.MaxDisplacementM<=0.001);
 Settings.Gravity=FVector3d(0,0,9.81); Settings.CorrectionReservationJ=0;
 if(!TestTrue(TEXT("opposite gravity correction loss"),Stage(&B,1,Planes,Settings,Certified,nullptr,*S,*Out,F))) { return false; }
 TestTrue(TEXT("measured negative work named loss"),Out->Work.CorrectionLossJ>0.00098&&Out->Work.CorrectionWorkJ==0); TestEqual(TEXT("negative work not cooling"),Out->HeatJ[0],0.0);
 B.Shape.Mode=EShapeMode::DeclaredWaterCuboid; RoomPlanes(Planes); Settings=FSettings{};
 TestTrue(TEXT("water staged no fracture"),Stage(&B,1,Planes,Settings,Certified,nullptr,*S,*Out,F));
 B.Shape.Mode=EShapeMode::CoverRequiresSupport; Out->Count=77; TestFalse(TEXT("cover never stone fallback"),Stage(&B,1,Planes,Settings,Certified,nullptr,*S,*Out,F)); TestTrue(TEXT("cover staged reason"),F==EFailure::ShapeNotReady); TestEqual(TEXT("cover staged rollback"),Out->Count,77);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneContactStagedCaps,"Game.Runes.Physics.FullRoom.Contact.StagedCaps",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneContactStagedCaps::RunTest(const FString&)
{
 using namespace RuneRoomContact; TUniquePtr<FScratch> S=MakeUnique<FScratch>(); TUniquePtr<FResult> Out=MakeUnique<FResult>(); TUniquePtr<FBodyView[]> B(new FBodyView[MaxBodies]);
 RuneRoomContact::FPlane P[6]; RoomPlanes(P); FSettings Settings; EFailure F;
 for(int32 I=0;I<MaxBodies;++I) { if(!TestTrue(TEXT("cap body prerequisite"),Body(B[I],uint64(I+1)))) { return false; } }
 Out->Count=81; Out->HeatJ[0]=93;
 TestFalse(TEXT("staged 2049th pair rejects"),Stage(B.Get(),MaxBodies,P,Settings,Certified,nullptr,*S,*Out,F)); TestTrue(TEXT("staged overflow reason"),F==EFailure::PairOverflow); TestEqual(TEXT("staged overflow count rollback"),Out->Count,81); TestEqual(TEXT("staged overflow heat rollback"),Out->HeatJ[0],93.0);
 for(int32 I=0;I<64;++I) { B[I].Rigid.State.COMWorldM.X=0; }
 B[64].Rigid.State.COMWorldM.X=1.1;
 for(int32 I=0;I<32;++I) { B[I].Shape.Boxes[0].Half.X=0.7; }
 int32 Pairs=0; FWork W;
 TestTrue(TEXT("exact 2048 broadphase admitted"),Prepare(B.Get(),65,Certified,nullptr,*S,Pairs,W,F)); TestEqual(TEXT("exact pair cap"),Pairs,2048);
 B[64].Shape.Boxes[0].Half.X=0.7; TestFalse(TEXT("above exact cap"),Prepare(B.Get(),65,Certified,nullptr,*S,Pairs,W,F)); TestTrue(TEXT("above cap reason"),F==EFailure::PairOverflow);
 FBodyView Pair[2];
 if(!TestTrue(TEXT("pair A prerequisite"),Body(Pair[0],1))||!TestTrue(TEXT("pair B prerequisite"),Body(Pair[1],2))) { return false; }
 Pair[0].Rigid.State.COMWorldM.X=-0.5; Pair[1].Rigid.State.COMWorldM.X=0.5;
 Pair[0].Rigid.State.VelocityMs.X=1; Pair[1].Rigid.State.VelocityMs.X=-1;
 const bool Accepted=Stage(Pair,2,P,Settings,Certified,nullptr,*S,*Out,F);
 TestTrue(TEXT("face fixed iterations converge or reject accuracy"),Accepted||F==EFailure::Accuracy);
 if(Accepted) { TestTrue(TEXT("pair opposite momentum"),(Out->States[0].VelocityMs+Out->States[1].VelocityMs).Size()<1.e-10); TestTrue(TEXT("pair angular conservation"),Out->Work.AngularResidual<1.e-10); TestTrue(TEXT("pair dissipation audit"),FMath::Abs(Out->HeatJ[0]+Out->HeatJ[1]+Out->Work.ImpulseEnergyDeltaJ)<1.e-10); }
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneContactCompoundWitnesses,"Game.Runes.Physics.FullRoom.Contact.CompoundWitnesses",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneContactCompoundWitnesses::RunTest(const FString&)
{
 using namespace RuneRoomContact;
 TUniquePtr<FScratch> S=MakeUnique<FScratch>(); TUniquePtr<FResult> Out=MakeUnique<FResult>();
 FBodyView Bodies[2]; RuneRoomContact::FPlane Planes[6]; FSettings Settings; EFailure Failure;
 if(!TestTrue(TEXT("compound A prerequisite"),Body(Bodies[0],1))||!TestTrue(TEXT("compound B prerequisite"),Body(Bodies[1],2))) { return false; }
 Bodies[0].Shape.BoxCount=2;
 for(int32 I=0;I<2;++I)
 {
  Bodies[0].Shape.Boxes[I].Center=FVector3d(I==0?-1:1,0,0);
  Bodies[0].Shape.Boxes[I].Half=FVector3d(0.25,0.25,0.5);
 }
 Bodies[1].Shape.Boxes[0].Half=FVector3d(2,0.5,0.5);
 Bodies[1].Rigid.State.COMWorldM.Z=1;
 int32 RawPairCount=0,RawShellCount=0;
 RoomPlanes(Planes); Planes[4].Offset=-0.5;
 for(int32 I=0;I<2;++I)
 {
  FWorldBox A,B; RuneRoomContact::FGeometry PairGeometry,ShellGeometry; FWork Work;
  if(!TestTrue(TEXT("compound world A"),WorldBox(Bodies[0].Shape.Boxes[I],Bodies[0].Rigid.State,A,Failure))||
     !TestTrue(TEXT("compound world B"),WorldBox(Bodies[1].Shape.Boxes[0],Bodies[1].Rigid.State,B,Failure))||
     !TestTrue(TEXT("compound raw pair"),Intersect(A,B,PairGeometry,Work,Failure))||
     !TestTrue(TEXT("compound raw shell"),PlaneContact(A,Planes[4],ShellGeometry,Work,Failure))) { return false; }
  RawPairCount+=PairGeometry.Count; RawShellCount+=ShellGeometry.Count;
 }
 TestEqual(TEXT("eight distinct pair witnesses before reduction"),RawPairCount,8);
 TestEqual(TEXT("eight distinct shell witnesses before reduction"),RawShellCount,8);
 for(int32 Shell=0;Shell<2;++Shell)
 {
  RoomPlanes(Planes); if(Shell) { Planes[4].Offset=-0.5; }
  const int32 Count=Shell?1:2;
  if(!TestTrue(TEXT("stationary compound stage succeeds"),Stage(Bodies,Count,Planes,Settings,Certified,nullptr,*S,*Out,Failure))) { return false; }
  const FConstraint First=S->Constraints[0];
  TestEqual(TEXT("final solver point bound unchanged"),First.Count,MaxPoints);
  TestEqual(TEXT("four final contacts"),Out->Work.Contacts,MaxPoints);
  TestEqual(TEXT("no stationary impulse work"),Out->Work.ImpulseEnergyDeltaJ,0.0);
  TestEqual(TEXT("no stationary heat"),Out->HeatJ[0],0.0);
  TestEqual(TEXT("stationary angular audit"),Out->Work.AngularResidual,0.0);
  for(int32 I=0;I<MaxPoints;++I)
  {
   TestEqual(TEXT("raw witnesses do not overwrite normal impulses"),First.NormalImpulse[I],0.0);
   TestEqual(TEXT("raw witnesses do not overwrite tangent U"),First.TangentU[I],0.0);
   TestEqual(TEXT("raw witnesses do not overwrite tangent V"),First.TangentV[I],0.0);
   TestEqual(TEXT("raw witnesses do not overwrite targets"),First.Target[I],0.0);
  }
  if(!TestTrue(TEXT("repeat compound stage"),Stage(Bodies,Count,Planes,Settings,Certified,nullptr,*S,*Out,Failure))) { return false; }
  for(int32 I=0;I<MaxPoints;++I)
  {
   TestTrue(TEXT("deterministic final position"),S->Constraints[0].Points[I].Position==First.Points[I].Position);
   TestEqual(TEXT("deterministic final feature"),S->Constraints[0].Points[I].Feature,First.Points[I].Feature);
  }
 }
 Bodies[0].Shape.BoxCount=3;
 for(int32 I=0;I<3;++I)
 {
  Bodies[0].Shape.Boxes[I].Center=FVector3d(I-1,0,0);
  Bodies[0].Shape.Boxes[I].Half=FVector3d(0.2,0.25,0.5);
 }
 for(int32 Shell=0;Shell<2;++Shell)
 {
  RoomPlanes(Planes); if(Shell) { Planes[4].Offset=-0.5; }
  Out->Count=67; Out->HeatJ[0]=89; Out->Work.Contacts=71;
  TestFalse(TEXT("more than eight witnesses rejects whole candidate"),Stage(Bodies,Shell?1:2,Planes,Settings,Certified,nullptr,*S,*Out,Failure));
  TestTrue(TEXT("raw witness capacity reason"),Failure==EFailure::Capacity);
  TestEqual(TEXT("overflow output count untouched"),Out->Count,67);
  TestEqual(TEXT("overflow output heat untouched"),Out->HeatJ[0],89.0);
  TestEqual(TEXT("overflow output work untouched"),Out->Work.Contacts,71);
 }
 return true;
}
#endif
