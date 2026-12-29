#include "RuneRoomRigidBody.h"
#include "RunePhysicsRoomSI.h"
#include "Misc/AutomationTest.h"
#include <limits>

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
 bool Cube(RuneRoomRigidBody::FMassProperties& Out,double Density=1,const FVector3d& Center=FVector3d::ZeroVector,const FVector3d& Size=FVector3d(1,1,1))
 { RuneRoomRigidBody::FMoments M;RuneRoomRigidBody::EFailure F;return RuneRoomRigidBody::AccumulateCell(Center,Size,Density,M,F)&&RuneRoomRigidBody::FinalizeMass(M,Out,F); }
 bool Same(const RuneRoomRigidBody::FState& A,const RuneRoomRigidBody::FState& B)
 { return A.COMWorldM==B.COMWorldM&&A.VelocityMs==B.VelocityMs&&A.AngularMomentumWorld==B.AngularMomentumWorld&&A.QBodyToWorld.X==B.QBodyToWorld.X&&A.QBodyToWorld.Y==B.QBodyToWorld.Y&&A.QBodyToWorld.Z==B.QBodyToWorld.Z&&A.QBodyToWorld.W==B.QBodyToWorld.W; }
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRigidMassInertia,"Game.Runes.Physics.FullRoom.MassInertia",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRigidMassInertia::RunTest(const FString&)
{
 using RuneRoomRigidBody::EFailure;
 using namespace RuneRoomRigidBody; EFailure F;FMassProperties P;
 if(!TestTrue(TEXT("analytic cuboid"),Cube(P,2,FVector3d(10,20,30),FVector3d(2,3,4)))) return false;
 TestEqual(TEXT("density times volume"),P.MassKg,48.0);TestTrue(TEXT("COM"),P.COMLocalM==FVector3d(10,20,30));
 TestEqual(TEXT("intrinsic XX"),P.BodyInertia.XX,100.0);TestEqual(TEXT("intrinsic YY"),P.BodyInertia.YY,80.0);TestEqual(TEXT("intrinsic ZZ"),P.BodyInertia.ZZ,52.0);
 FMoments M;
 TestTrue(TEXT("first exact density"),AccumulateCell(FVector3d(0,0,0),FVector3d(1,1,1),1,M,F));
 TestTrue(TEXT("second exact density"),AccumulateCell(FVector3d(2,2,0),FVector3d(1,1,1),3,M,F));
 if(!TestTrue(TEXT("asymmetric finalize"),FinalizeMass(M,P,F))) return false;
 TestEqual(TEXT("mass heterogeneous"),P.MassKg,4.0);TestTrue(TEXT("mass not volume COM"),(P.COMLocalM-FVector3d(1.5,1.5,0)).Size()<1.e-12);
 TestTrue(TEXT("parallel axis XX"),FMath::Abs(P.BodyInertia.XX-11.0/3)<1.e-12);TestEqual(TEXT("negative XY product"),P.BodyInertia.XY,-3.0);
 TestTrue(TEXT("full ZZ"),FMath::Abs(P.BodyInertia.ZZ-20.0/3)<1.e-12);
 FVector3d X(7,8,9),Out;TestTrue(TEXT("offdiagonal solve"),SolveSPD(P.BodyInertia,P.BodyInertia.Apply(X),Out,F));TestTrue(TEXT("solve oracle"),(Out-X).Size()<1.e-10);
 FTensor R;const FQuat4d Q(FVector3d(0,0,1),PI/2);
 TestTrue(TEXT("tensor rotation"),RotateTensor(P.BodyInertia,Q,R,F));TestTrue(TEXT("rotation flips XY"),FMath::Abs(R.XY-3)<1.e-12);
 const FVector3d Sentinel(123,456,789);Out=Sentinel;
 TestFalse(TEXT("singular rejects"),SolveSPD({1,1,0,0,0,0},X,Out,F));TestTrue(TEXT("singular output unchanged"),Out==Sentinel);
 TestFalse(TEXT("indefinite offdiagonal rejects"),SolveSPD({1,1,1,2,0,0},X,Out,F));TestTrue(TEXT("indefinite output unchanged"),Out==Sentinel);
 TestFalse(TEXT("ill-conditioned rejects"),SolveSPD({1,1,1.e-12,0,0,0},X,Out,F));TestTrue(TEXT("conditioning failure"),F==EFailure::Conditioning);
 const FMassProperties Old=P;M.Cells=RuneRoomRigidBody::MaxCells;
 TestFalse(TEXT("cell capacity rejects"),AccumulateCell(FVector3d(9,9,9),FVector3d(1,1,1),1,M,F));TestEqual(TEXT("count unchanged"),M.Cells,RuneRoomRigidBody::MaxCells);
 TestFalse(TEXT("negative density rejects"),Cube(P,-1));TestEqual(TEXT("mass output unchanged"),P.MassKg,Old.MassKg);
 FMoments Bad;TestFalse(TEXT("overflow rejects"),AccumulateCell(FVector3d::ZeroVector,FVector3d(1.e200,1.e200,1.e200),1,Bad,F));TestEqual(TEXT("overflow unchanged"),Bad.Cells,0);
 TestFalse(TEXT("NaN rejects"),AccumulateCell(FVector3d::ZeroVector,FVector3d(1,1,1),std::numeric_limits<double>::quiet_NaN(),Bad,F));
 FMoments Shifted;const FVector3d Offset(1.e9,-1.e9,1.e9);FMassProperties Shift;
 TestTrue(TEXT("large-anchor first"),AccumulateCell(Offset,FVector3d(1,1,1),1,Shifted,F));TestTrue(TEXT("large-anchor second"),AccumulateCell(Offset+FVector3d(2,2,0),FVector3d(1,1,1),3,Shifted,F));
 TestTrue(TEXT("large-anchor finalize"),FinalizeMass(Shifted,Shift,F));TestEqual(TEXT("anchor stable offdiagonal"),Shift.BodyInertia.XY,Old.BodyInertia.XY);
 FTensor TensorSentinel={9,8,7,6,5,4};R=TensorSentinel;FQuat4d BadQ=FQuat4d::Identity;BadQ.W=1+1.e-7;
 TestFalse(TEXT("quaternion gate not 1e-4"),RotateTensor(Old.BodyInertia,BadQ,R,F));TestEqual(TEXT("rotation output unchanged"),R.XY,TensorSentinel.XY);
 FTensor Rotated;TestTrue(TEXT("covariance tensor"),RotateTensor(Old.BodyInertia,Q,Rotated,F));
 FVector3d RotatedSolve;TestTrue(TEXT("rotation covariance solve"),SolveSPD(Rotated,Q.RotateVector(Old.BodyInertia.Apply(X)),RotatedSolve,F));TestTrue(TEXT("rotation covariance oracle"),(RotatedSolve-Q.RotateVector(X)).Size()<1.e-10);
 FSum Comp;TestTrue(TEXT("compensated huge"),Comp.Add(1.e16));TestTrue(TEXT("compensated small"),Comp.Add(1));TestTrue(TEXT("compensated cancellation"),Comp.Add(-1.e16));TestEqual(TEXT("compensated oracle"),Comp.Total(),1.0);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRigidAngularFreeMotion,"Game.Runes.Physics.FullRoom.AngularFreeMotion",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRigidAngularFreeMotion::RunTest(const FString&)
{
 using RuneRoomRigidBody::EFailure;
 using namespace RuneRoomRigidBody;EFailure F;FMassProperties M;if(!TestTrue(TEXT("cube prerequisite"),Cube(M,6))) return false;
 FState S;S.COMWorldM=FVector3d(1,2,3);S.VelocityMs=FVector3d(2,0,0);S.AngularMomentumWorld=FVector3d(0,0,2);
 FState A;const FVector3d G(0,0,-9.81);
 if(!TestTrue(TEXT("spherical free step"),AdvanceFree(M,S,G,RuneRoomSI::Step,A,F))) return false;
 // Spherical Cayley oracle: angle=2 atan(omega*dt/2), second-order exact-axis rotation.
 const FQuat4d Expected(FVector3d(0,0,1),2*FMath::Atan(RuneRoomSI::Step));
 TestTrue(TEXT("analytic orientation"),FMath::Abs(A.QBodyToWorld.Z-Expected.Z)<1.e-12&&FMath::Abs(A.QBodyToWorld.W-Expected.W)<1.e-12);
 TestTrue(TEXT("ballistic COM"),(A.COMWorldM-(S.COMWorldM+S.VelocityMs*RuneRoomSI::Step+G*(0.5*RuneRoomSI::Step*RuneRoomSI::Step))).Size()<1.e-12);
 TestTrue(TEXT("world L exact"),A.AngularMomentumWorld==S.AngularMomentumWorld);
 // Asymmetric torque-free oracle: constant world L, bounded energy drift, non-principal omega evolves.
 if(!TestTrue(TEXT("asymmetric mass prerequisite"),Cube(M,1,FVector3d::ZeroVector,FVector3d(1,2,3)))) return false;
 S=FState();S.AngularMomentumWorld=FVector3d(0.3,0.4,0.5);S.QBodyToWorld=FQuat4d(FVector3d(0,1,0),0.4);
 FEnergy Initial,Final;if(!TestTrue(TEXT("initial energy prerequisite"),Energy(M,S,FVector3d::ZeroVector,Initial,F))) return false;
 FVector3d InitialW;if(!TestTrue(TEXT("initial omega prerequisite"),Omega(M,S,InitialW,F))) return false;
 for(int32 I=0;I<1200;++I)
 {
  if(!TestTrue(TEXT("10s asymmetric bounded free step"),AdvanceFree(M,S,FVector3d::ZeroVector,RuneRoomSI::Step,A,F))) return false;
  TestTrue(TEXT("L never projected"),A.AngularMomentumWorld==S.AngularMomentumWorld);
  TestTrue(TEXT("quaternion norm <=1e-8"),FMath::Abs(A.QBodyToWorld.SizeSquared()-1)<=1.e-8);S=A;
 }
 if(!TestTrue(TEXT("final energy prerequisite"),Energy(M,S,FVector3d::ZeroVector,Final,F))) return false;FVector3d FinalW;if(!TestTrue(TEXT("final omega prerequisite"),Omega(M,S,FinalW,F))) return false;
 TestTrue(TEXT("10s drift <=0.1 percent"),FMath::Abs(Final.SpinJ-Initial.SpinJ)<=0.001*Initial.SpinJ);
 TestTrue(TEXT("not spherical angular shortcut"),(FinalW-InitialW).Size()>1.e-5);
 const FState Sentinel=S;A=Sentinel;FState Bad=S;Bad.QBodyToWorld.W=2;
 TestFalse(TEXT("bad input quaternion"),AdvanceFree(M,Bad,G,RuneRoomSI::Step,A,F));TestTrue(TEXT("bad q candidate unchanged"),Same(A,Sentinel));
 TestFalse(TEXT("large step rejected"),AdvanceFree(M,S,G,1,A,F));TestTrue(TEXT("large step unchanged"),Same(A,Sentinel));
 Bad=S;Bad.AngularMomentumWorld=FVector3d(1.e200,0,0);TestFalse(TEXT("overflow spin rejected"),AdvanceFree(M,Bad,G,RuneRoomSI::Step,A,F));TestTrue(TEXT("overflow spin unchanged"),Same(A,Sentinel));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRigidImpulseChannels,"Game.Runes.Physics.FullRoom.EnergyChannels",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRigidImpulseChannels::RunTest(const FString&)
{
 using RuneRoomRigidBody::EFailure;
 using namespace RuneRoomRigidBody;EFailure F;FMassProperties M;if(!TestTrue(TEXT("cube prerequisite"),Cube(M,6))) return false;
 FState S,A;double Work=-123;
 if(!TestTrue(TEXT("point impulse"),ApplyImpulse(M,S,FVector3d(1,0,0),FVector3d(0,2,0),A,Work,F))) return false;
 TestTrue(TEXT("leverarm angular impulse"),A.AngularMomentumWorld==FVector3d(0,0,2));TestTrue(TEXT("linear impulse"),(A.VelocityMs-FVector3d(0,1.0/3,0)).Size()<1.e-12);
 TestTrue(TEXT("translation plus spin work"),FMath::Abs(Work-7.0/3)<1.e-12);
 FEnergy E;if(!TestTrue(TEXT("impulse energy prerequisite"),Energy(M,A,FVector3d::ZeroVector,E,F))) return false;TestTrue(TEXT("spin counted once"),FMath::Abs(E.SpinJ-2)<1.e-12);
 FState B;if(!TestTrue(TEXT("braking prerequisite"),ApplyImpulse(M,A,FVector3d(1,0,0),FVector3d(0,-2,0),B,Work,F))) return false;
 TestTrue(TEXT("braking signed recovery"),FMath::Abs(Work+7.0/3)<1.e-12);
 const FState Sentinel=A;B=Sentinel;Work=77;
 TestFalse(TEXT("nonfinite point"),ApplyImpulse(M,S,FVector3d(std::numeric_limits<double>::infinity(),0,0),FVector3d(1,0,0),B,Work,F));TestTrue(TEXT("impulse state unchanged"),Same(B,Sentinel));TestEqual(TEXT("impulse work unchanged"),Work,77.0);
 TestFalse(TEXT("incremental independent rejection"),RuneRoomSI::IncrementalEnergyValid(0.02,1));
 TestTrue(TEXT("incremental small residual"),RuneRoomSI::IncrementalEnergyValid(0.001,1));TestFalse(TEXT("negative affected energy"),RuneRoomSI::IncrementalEnergyValid(0,-1));
 FRuneRoomLedger Ledger;Ledger.InitialJ=1.e12;Ledger.ThermalJ=1.e12+0.02;TestTrue(TEXT("legacy baseline gate retained"),Ledger.Reconcile());TestFalse(TEXT("incremental gate not masked"),RuneRoomSI::IncrementalEnergyValid(0.02,1));
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRigidTransfer,"Game.Runes.Physics.FullRoom.RigidTransferContracts",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRigidTransfer::RunTest(const FString&)
{
 using RuneRoomRigidBody::EFailure;
 using namespace RuneRoomRigidBody;EFailure F;FBody Parent,Children[2];FMoments Moments;
 if(!AccumulateCell(FVector3d(-1,-1,0),FVector3d(1,1,1),1,Moments,F)||!AccumulateCell(FVector3d(1,1,0),FVector3d(1,1,1),3,Moments,F)||!FinalizeMass(Moments,Parent.Mass,F)) return false;
 Parent.State.COMWorldM=FVector3d(3,4,5);Parent.State.QBodyToWorld=FQuat4d(FVector3d(0,0,1),0.7);Parent.State.VelocityMs=FVector3d(1,-2,3);
 const FVector3d W(0.1,0.2,0.3);FTensor World;if(!RotateTensor(Parent.Mass.BodyInertia,Parent.State.QBodyToWorld,World,F)) return false;Parent.State.AngularMomentumWorld=World.Apply(W);
 for(int32 I=0;I<2;++I)
 {
  if(!Cube(Children[I].Mass,I==0?1:3,FVector3d(I==0?-1:1,I==0?-1:1,0))) return false;
  const FVector3d R=Parent.State.QBodyToWorld.RotateVector(Children[I].Mass.COMLocalM-Parent.Mass.COMLocalM);
  Children[I].State=Parent.State;Children[I].State.COMWorldM+=R;Children[I].State.VelocityMs+=FVector3d::CrossProduct(W,R);
  if(!RotateTensor(Children[I].Mass.BodyInertia,Parent.State.QBodyToWorld,World,F)) return false;Children[I].State.AngularMomentumWorld=World.Apply(W);
 }
 FTransferDiagnostics D;FChannels Ch;const FVector3d Ref(2,-1,3),G(0,0,-9.81);
 TestTrue(TEXT("rigid partition P L K U tensor"),ValidateTransfer(Parent,Children,2,nullptr,0,Ch,Ref,G,D,F));
 TestTrue(TEXT("physical removed carrier included"),ValidateTransfer(Parent,Children,1,Children+1,1,Ch,Ref,G,D,F));
 Ch.LossJ=100;D.EnergyResidualJ=765;
 TestFalse(TEXT("scalar loss cannot replace removed mass"),ValidateTransfer(Parent,Children,1,nullptr,0,Ch,Ref,G,D,F));TestEqual(TEXT("failed diagnostics unchanged"),D.EnergyResidualJ,765.0);
 Ch=FChannels();Ch.FractureJ=5;Ch.MagicJ=5;TestTrue(TEXT("funded creation channels"),ValidateTransfer(Parent,Children,2,nullptr,0,Ch,Ref,G,D,F));
 Ch.MagicJ=0;D.EnergyResidualJ=765;TestFalse(TEXT("unfunded fracture rejects"),ValidateTransfer(Parent,Children,2,nullptr,0,Ch,Ref,G,D,F));TestEqual(TEXT("energy failure diagnostics unchanged"),D.EnergyResidualJ,765.0);
 Ch=FChannels();Children[0].State.VelocityMs.X+=1;TestFalse(TEXT("momentum corruption"),ValidateTransfer(Parent,Children,2,nullptr,0,Ch,Ref,G,D,F));Children[0].State.VelocityMs.X-=1;
 Children[0].State.AngularMomentumWorld.Z+=1;TestFalse(TEXT("angular corruption"),ValidateTransfer(Parent,Children,2,nullptr,0,Ch,Ref,G,D,F));Children[0].State.AngularMomentumWorld.Z-=1;
 TestFalse(TEXT("capacity before dereference"),ValidateTransfer(Parent,Children,RuneRoomRigidBody::MaxBodies,Children,1,Ch,Ref,G,D,F));TestEqual(TEXT("capacity diagnostics unchanged"),D.EnergyResidualJ,765.0);
 // Same mass/COM/P/L but extra equal opposite relative velocity: no thermal cooling funding.
 FBody Pair[2]= {Children[0],Children[1]};const FVector3d Along=Pair[1].State.COMWorldM-Pair[0].State.COMWorldM;
 Pair[0].State.VelocityMs+=Along;Pair[1].State.VelocityMs-=Along/3;
 FEnergy A,B,C;if(!TestTrue(TEXT("kick energy prerequisites"),Energy(Parent.Mass,Parent.State,G,A,F)&&Energy(Pair[0].Mass,Pair[0].State,G,B,F)&&Energy(Pair[1].Mass,Pair[1].State,G,C,F))) return false;
 Ch.ThermalDeltaJ=A.MechanicalJ()-B.MechanicalJ()-C.MechanicalJ();
 TestFalse(TEXT("cooling cannot fund kick"),ValidateTransfer(Parent,Pair,2,nullptr,0,Ch,Ref,G,D,F));TestTrue(TEXT("explicit unfunded work reason"),F==EFailure::UnfundedWork);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRigidRepairRegression,"Game.Runes.Physics.FullRoom.RepairRegression",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRigidRepairRegression::RunTest(const FString&)
{
 using RuneRoomRigidBody::EFailure;
 using namespace RuneRoomRigidBody;EFailure F=EFailure::None;
 FMassProperties M;M.MassKg=1;M.VolumeM3=1;M.BodyInertia={1,2,10,0,0,0};
 if(!TestTrue(TEXT("diagonal inertia prerequisite"),ValidateMass(M,F))) return false;
 FState S,A;S.AngularMomentumWorld=M.BodyInertia.Apply(FVector3d(10,10,10));
 FEnergy Initial,Final;
 if(!TestTrue(TEXT("diagonal initial energy prerequisite"),Energy(M,S,FVector3d::ZeroVector,Initial,F))) return false;
 if(!TestTrue(TEXT("moderate-rate Newton step"),AdvanceFree(M,S,FVector3d::ZeroVector,RuneRoomSI::Step,A,F))) return false;
 if(!TestTrue(TEXT("diagonal final energy prerequisite"),Energy(M,A,FVector3d::ZeroVector,Final,F))) return false;
 TestTrue(TEXT("unchanged strict spin gate"),FMath::Abs(Final.SpinJ-Initial.SpinJ)<=1.e-10*FMath::Max(1.0,Initial.SpinJ));
 TestTrue(TEXT("diagonal world L exact"),A.AngularMomentumWorld==S.AngularMomentumWorld);
 const FState Sentinel=A;M.BodyInertia.ZZ=1.e-12;A=Sentinel;
 TestFalse(TEXT("conditioning rollback"),AdvanceFree(M,S,FVector3d::ZeroVector,RuneRoomSI::Step,A,F));
 TestTrue(TEXT("conditioning entire state unchanged"),Same(A,Sentinel));
 FBody Parent,Children[2];FMoments Moments;
 if(!TestTrue(TEXT("partition mass prerequisites"),AccumulateCell(FVector3d(-1,-1,0),FVector3d(1,1,1),1,Moments,F)&&AccumulateCell(FVector3d(1,1,0),FVector3d(1,1,1),3,Moments,F)&&FinalizeMass(Moments,Parent.Mass,F))) return false;
 for(int32 I=0;I<2;++I)
 {
  if(!TestTrue(TEXT("child mass prerequisite"),Cube(Children[I].Mass,I==0?1:3,FVector3d(I==0?-1:1,I==0?-1:1,0)))) return false;
  Children[I].State.COMWorldM=Children[I].Mass.COMLocalM;
 }
 Parent.State.COMWorldM=Parent.Mass.COMLocalM;
 const FTransferDiagnostics DS={11,22,33,44,55,66};
 auto Unchanged=[&](const FTransferDiagnostics& D) { return D.MassResidual==DS.MassResidual&&D.COMResidual==DS.COMResidual&&D.MomentumResidual==DS.MomentumResidual&&D.AngularResidual==DS.AngularResidual&&D.EnergyResidualJ==DS.EnergyResidualJ&&D.InertiaResidual==DS.InertiaResidual; };
 for(int32 Background=0;Background<2;++Background)
 {
  const FVector3d Velocity(0,0,Background==0?0:1.e6),Offset=Background==0?FVector3d::ZeroVector:FVector3d(1.e9,-1.e9,1.e9);
  FBody P=Parent,C[2]={Children[0],Children[1]};P.State.COMWorldM+=Offset;P.State.VelocityMs=Velocity;
  for(int32 I=0;I<2;++I) { C[I].State.COMWorldM+=Offset;C[I].State.VelocityMs=Velocity; }
  for(int32 Reference=0;Reference<2;++Reference)
  {
   const FVector3d Ref=Reference==0?P.State.COMWorldM:FVector3d(-1.e12,1.e12,-1.e12);
   FChannels Ch;FTransferDiagnostics D=DS;
   if(!TestTrue(TEXT("unchanged partition invariant"),ValidateTransfer(P,C,2,nullptr,0,Ch,Ref,FVector3d::ZeroVector,D,F))) return false;
   Ch.FractureJ=5;D=DS;
   TestFalse(TEXT("background cannot fund fracture"),ValidateTransfer(P,C,2,nullptr,0,Ch,Ref,FVector3d::ZeroVector,D,F));
   TestTrue(TEXT("fracture failure reason"),F==EFailure::UnfundedWork);TestTrue(TEXT("all diagnostics rollback"),Unchanged(D));
   Ch=FChannels();Ch.FractureJ=5;Ch.MagicJ=1.e12;Ch.ExternalJ=-1.e12;D=DS;
   TestFalse(TEXT("cancelling funding cannot widen fracture tolerance"),ValidateTransfer(P,C,2,nullptr,0,Ch,Ref,FVector3d::ZeroVector,D,F));
   TestTrue(TEXT("cancelling fracture failure reason"),F==EFailure::UnfundedWork);TestTrue(TEXT("cancelling fracture diagnostics rollback"),Unchanged(D));
   Ch=FChannels();Ch.FractureJ=5;Ch.MagicJ=5;TestTrue(TEXT("same background funded fracture"),ValidateTransfer(P,C,2,nullptr,0,Ch,Ref,FVector3d::ZeroVector,D,F));
   FBody Kick[2]={C[0],C[1]};const FVector3d Along(2,2,0);Kick[0].State.VelocityMs+=Along;Kick[1].State.VelocityMs-=Along/3;
   Ch=FChannels();Ch.ThermalDeltaJ=-16.0/3;D=DS;
   TestFalse(TEXT("background cooling cannot fund kick"),ValidateTransfer(P,Kick,2,nullptr,0,Ch,Ref,FVector3d::ZeroVector,D,F));
   TestTrue(TEXT("kick failure reason"),F==EFailure::UnfundedWork);TestTrue(TEXT("kick diagnostics rollback"),Unchanged(D));
   Ch.MagicJ=1.e12;Ch.ExternalJ=-1.e12;D=DS;
   TestFalse(TEXT("cancelling funding cannot authorize cooling kick"),ValidateTransfer(P,Kick,2,nullptr,0,Ch,Ref,FVector3d::ZeroVector,D,F));
   TestTrue(TEXT("cancelling kick failure reason"),F==EFailure::UnfundedWork);TestTrue(TEXT("cancelling kick diagnostics rollback"),Unchanged(D));
   Ch=FChannels();Ch.ExternalJ=16.0/3;
   TestTrue(TEXT("same background funded kick"),ValidateTransfer(P,Kick,2,nullptr,0,Ch,Ref,FVector3d::ZeroVector,D,F));
   Kick[0].State.VelocityMs.X+=1;D=DS;
   TestFalse(TEXT("reference cannot mask momentum corruption"),ValidateTransfer(P,Kick,2,nullptr,0,Ch,Ref,FVector3d::ZeroVector,D,F));TestTrue(TEXT("corruption diagnostics rollback"),Unchanged(D));
  }
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRigidSignedChannels,"Game.Runes.Physics.FullRoom.SignedChannelPermutations",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneRigidSignedChannels::RunTest(const FString&)
{
 using RuneRoomRigidBody::EFailure;
 using namespace RuneRoomRigidBody;EFailure F=EFailure::None;FBody Parent;
 if(!TestTrue(TEXT("signed channel mass prerequisite"),Cube(Parent.Mass))) return false;
 const int32 Permutations[6][3]={{0,1,2},{0,2,1},{1,0,2},{1,2,0},{2,0,1},{2,1,0}};
 const double Remainders[]={0,1,3,4,5,-1,-3,-5};
 const double Magnitudes[]={1.e12,1.e16,1.e20};
 const FTransferDiagnostics Sentinel={11,22,33,44,55,66};
 auto Unchanged=[&](const FTransferDiagnostics& D) { return D.MassResidual==Sentinel.MassResidual&&D.COMResidual==Sentinel.COMResidual&&D.MomentumResidual==Sentinel.MomentumResidual&&D.AngularResidual==Sentinel.AngularResidual&&D.EnergyResidualJ==Sentinel.EnergyResidualJ&&D.InertiaResidual==Sentinel.InertiaResidual; };
 for(double Huge:Magnitudes) for(double Small:Remainders) for(int32 Mode=0;Mode<4;++Mode)
 {
  bool FirstAccepted=false;EFailure FirstFailure=EFailure::None;double FirstResidual=0;
  for(int32 P=0;P<6;++P)
  {
   const double Terms[3]={Huge,Small,-Huge};FChannels Ch;
   Ch.MagicJ=Terms[Permutations[P][0]];Ch.ExternalJ=Terms[Permutations[P][1]];Ch.ConstraintJ=Terms[Permutations[P][2]];
   if(Mode==0) { Ch.FractureJ=FMath::Max(0.0,Small);Ch.ThermalDeltaJ=FMath::Min(0.0,Small); }
   if(Mode==1) { Ch.FractureJ=FMath::Max(0.0,Small)+1;Ch.ThermalDeltaJ=Small-Ch.FractureJ; }
   if(Mode==2) { Ch.ThermalDeltaJ=Small; }
   if(Mode==3) { Ch.ThermalDeltaJ=Small+0.02; }
   FTransferDiagnostics D=Sentinel;
   const bool Accepted=ValidateTransfer(Parent,&Parent,1,nullptr,0,Ch,FVector3d::ZeroVector,FVector3d::ZeroVector,D,F);
   const bool Expected=Mode==0||Mode==2;
   TestTrue(TEXT("signed channel exact oracle acceptance"),Accepted==Expected);
   if(!Accepted) { TestTrue(TEXT("signed channel all diagnostic rollback"),Unchanged(D));TestTrue(TEXT("signed channel exact failure reason"),F==(Mode==1?EFailure::UnfundedWork:EFailure::Conservation)); }
   else { TestTrue(TEXT("signed channel exact balance"),FMath::Abs(D.EnergyResidualJ)<1.e-12); }
   if(P==0) { FirstAccepted=Accepted;FirstFailure=F;FirstResidual=D.EnergyResidualJ; }
   else { TestTrue(TEXT("source permutation identical acceptance"),Accepted==FirstAccepted&&F==FirstFailure);TestEqual(TEXT("source permutation identical residual"),D.EnergyResidualJ,FirstResidual); }
  }
 }
 // Exact reported blocker: fracture4, cooling1, represented net funding3.
 for(int32 P=0;P<6;++P)
 {
  const double Terms[3]={1.e16,3,-1.e16};FChannels Ch;Ch.FractureJ=4;Ch.ThermalDeltaJ=-1;
  Ch.MagicJ=Terms[Permutations[P][0]];Ch.ExternalJ=Terms[Permutations[P][1]];Ch.ConstraintJ=Terms[Permutations[P][2]];
  FTransferDiagnostics D=Sentinel;
  TestFalse(TEXT("exact net3 cannot fund fracture4 with cooling1"),ValidateTransfer(Parent,&Parent,1,nullptr,0,Ch,FVector3d::ZeroVector,FVector3d::ZeroVector,D,F));
  TestTrue(TEXT("reported blocker unfunded reason"),F==EFailure::UnfundedWork);TestTrue(TEXT("reported blocker rollback"),Unchanged(D));
 }
 return true;
}
#endif
