#include "RuneRoomRigidBody.h"
#include "RunePhysicsRoomSI.h"

namespace RuneRoomRigidBody
{
namespace
{
 bool Fail(EFailure& F, EFailure Why) { F=Why; return false; }
 bool VFinite(const FVector3d& V) { return RuneRoomSI::Finite(V.X)&&RuneRoomSI::Finite(V.Y)&&RuneRoomSI::Finite(V.Z); }
 bool TFinite(const FTensor& T) { return RuneRoomSI::Finite(T.XX)&&RuneRoomSI::Finite(T.YY)&&RuneRoomSI::Finite(T.ZZ)&&RuneRoomSI::Finite(T.XY)&&RuneRoomSI::Finite(T.XZ)&&RuneRoomSI::Finite(T.YZ); }
 bool QValid(const FQuat4d& Q) { return RuneRoomSI::Finite(Q.X)&&RuneRoomSI::Finite(Q.Y)&&RuneRoomSI::Finite(Q.Z)&&RuneRoomSI::Finite(Q.W)&&FMath::Abs(Q.SizeSquared()-1)<=QuaternionTolerance; }
 bool SValid(const FState& S, EFailure& F)
 {
  if(!VFinite(S.COMWorldM)||!VFinite(S.VelocityMs)||!VFinite(S.AngularMomentumWorld)) return Fail(F,EFailure::NonFinite);
  if(!QValid(S.QBodyToWorld)) return Fail(F,EFailure::InvalidQuaternion);
  return true;
 }
 struct FCholesky
 {
  double Scale=0, A=0, B=0, C=0, D=0, E=0, G=0;
  FVector3d Solve(const FVector3d& V) const
  {
   const double X=V.X/A, Y=(V.Y-B*X)/C, Z=(V.Z-D*X-E*Y)/G;
   const double W=Z/G, U=(Y-E*W)/C, T=(X-B*U-D*W)/A;
   return FVector3d(T,U,W);
  }
 };
 bool Factor(const FTensor& T, FCholesky& Out, EFailure& F)
 {
  if(!TFinite(T)) return Fail(F,EFailure::NonFinite);
  FCholesky H; H.Scale=FMath::Max(T.XX,FMath::Max(T.YY,T.ZZ));
  if(H.Scale<=0||T.XX<=0||T.YY<=0||T.ZZ<=0) return Fail(F,EFailure::NonPositiveInertia);
  const double X=T.XX/H.Scale,Y=T.YY/H.Scale,Z=T.ZZ/H.Scale,XY=T.XY/H.Scale,XZ=T.XZ/H.Scale,YZ=T.YZ/H.Scale;
  H.A=FMath::Sqrt(X); H.B=XY/H.A; H.D=XZ/H.A;
  const double C2=Y-H.B*H.B;
  if(!RuneRoomSI::Finite(C2)||C2<=0) return Fail(F,EFailure::NonPositiveInertia);
  H.C=FMath::Sqrt(C2); H.E=(YZ-H.D*H.B)/H.C;
  const double G2=Z-H.D*H.D-H.E*H.E;
  if(!RuneRoomSI::Finite(G2)||G2<=0) return Fail(F,EFailure::NonPositiveInertia);
  H.G=FMath::Sqrt(G2);
  const FVector3d U=H.Solve(FVector3d(1,0,0)),V=H.Solve(FVector3d(0,1,0)),W=H.Solve(FVector3d(0,0,1));
  if(!VFinite(U)||!VFinite(V)||!VFinite(W)) return Fail(F,EFailure::Conditioning);
  const double Norm=FMath::Max(X+FMath::Abs(XY)+FMath::Abs(XZ),FMath::Max(Y+FMath::Abs(XY)+FMath::Abs(YZ),Z+FMath::Abs(XZ)+FMath::Abs(YZ)));
  const double InvNorm=FMath::Max(FMath::Abs(U.X)+FMath::Abs(V.X)+FMath::Abs(W.X),FMath::Max(FMath::Abs(U.Y)+FMath::Abs(V.Y)+FMath::Abs(W.Y),FMath::Abs(U.Z)+FMath::Abs(V.Z)+FMath::Abs(W.Z)));
  if(!RuneRoomSI::Finite(Norm*InvNorm)||Norm*InvNorm>MaxCondition) return Fail(F,EFailure::Conditioning);
  Out=H; F=EFailure::None; return true;
 }
 double TensorNorm(const FTensor& T) { return FMath::Max(FMath::Max(FMath::Abs(T.XX),FMath::Abs(T.YY)),FMath::Max(FMath::Abs(T.ZZ),FMath::Max(FMath::Abs(T.XY),FMath::Max(FMath::Abs(T.XZ),FMath::Abs(T.YZ))))); }
 FTensor TensorDifference(const FTensor& A,const FTensor& B) { return {A.XX-B.XX,A.YY-B.YY,A.ZZ-B.ZZ,A.XY-B.XY,A.XZ-B.XZ,A.YZ-B.YZ}; }
 // Newton Jacobian is nonsymmetric; bounded 3x3 pivoted elimination, not SPD fallback.
 bool SolveLinear3(const FVector3d Columns[3],const FVector3d& RHS,FVector3d& Out)
 {
  double A[3][4];double Scale=0;
  for(int32 R=0;R<3;++R) { for(int32 C=0;C<3;++C) { A[R][C]=Columns[C][R];Scale=FMath::Max(Scale,FMath::Abs(A[R][C])); } A[R][3]=RHS[R]; }
  if(!RuneRoomSI::Finite(Scale)||Scale<=0) return false;
  for(int32 C=0;C<3;++C)
  {
   int32 Pivot=C;for(int32 R=C+1;R<3;++R) if(FMath::Abs(A[R][C])>FMath::Abs(A[Pivot][C])) Pivot=R;
   if(!RuneRoomSI::Finite(A[Pivot][C])||FMath::Abs(A[Pivot][C])<=1.e-14*Scale) return false;
   for(int32 J=C;J<4;++J) { const double Temp=A[C][J];A[C][J]=A[Pivot][J];A[Pivot][J]=Temp; }
   for(int32 R=C+1;R<3;++R) { const double Factor=A[R][C]/A[C][C];for(int32 J=C;J<4;++J) A[R][J]-=Factor*A[C][J]; }
  }
  FVector3d X=FVector3d::ZeroVector;
  for(int32 R=2;R>=0;--R) { double V=A[R][3];for(int32 J=R+1;J<3;++J) V-=A[R][J]*X[J];X[R]=V/A[R][R]; }
  if(!VFinite(X)) return false;Out=X;return true;
 }
 bool Normalize(FQuat4d& Q)
 {
  const double N=Q.SizeSquared(); if(!RuneRoomSI::Finite(N)||N<=0) return false;
  const double S=1/FMath::Sqrt(N); Q.X*=S;Q.Y*=S;Q.Z*=S;Q.W*=S; return QValid(Q);
 }
}
FVector3d FTensor::Apply(const FVector3d& V) const { return FVector3d(XX*V.X+XY*V.Y+XZ*V.Z,XY*V.X+YY*V.Y+YZ*V.Z,XZ*V.X+YZ*V.Y+ZZ*V.Z); }
bool FSum::Add(double X)
{
 if(!RuneRoomSI::Finite(X)) return false;
 const double T=Value+X;
 const double C=Correction+(FMath::Abs(Value)>=FMath::Abs(X)?(Value-T)+X:(X-T)+Value);
 if(!RuneRoomSI::Finite(T)||!RuneRoomSI::Finite(C)||!RuneRoomSI::Finite(T+C)) return false;
 Value=T;Correction=C;return true;
}
bool AccumulateCell(const FVector3d& Center,const FVector3d& Size,double Density,FMoments& InOut,EFailure& F)
{
 if(!VFinite(Center)||!VFinite(Size)||!VFinite(InOut.AnchorM)||!RuneRoomSI::Finite(Density)) return Fail(F,EFailure::NonFinite);
 if(Density<=0||Size.X<=0||Size.Y<=0||Size.Z<=0) return Fail(F,EFailure::InvalidMass);
 if(InOut.Cells<0||InOut.Cells>=MaxCells) return Fail(F,EFailure::Capacity);
 FMoments C=InOut; if(C.Cells==0) C.AnchorM=Center;
 const FVector3d R=Center-C.AnchorM;
 const double Volume=Size.X*Size.Y*Size.Z, M=Density*Volume;
 if(!RuneRoomSI::Finite(Volume)||!RuneRoomSI::Finite(M)||Volume<=0||M<=0) return Fail(F,EFailure::InvalidMass);
 const double First[]={M*R.X,M*R.Y,M*R.Z};
 const double Second[]={M*R.X*R.X,M*R.Y*R.Y,M*R.Z*R.Z,M*R.X*R.Y,M*R.X*R.Z,M*R.Y*R.Z};
 const double Intrinsic[]={M*(Size.Y*Size.Y+Size.Z*Size.Z)/12,M*(Size.X*Size.X+Size.Z*Size.Z)/12,M*(Size.X*Size.X+Size.Y*Size.Y)/12};
 if(!C.Mass.Add(M)||!C.Volume.Add(Volume)) return Fail(F,EFailure::NonFinite);
 for(int32 I=0;I<3;++I) if(!C.First[I].Add(First[I])||!C.Intrinsic[I].Add(Intrinsic[I])) return Fail(F,EFailure::NonFinite);
 for(int32 I=0;I<6;++I) if(!C.Second[I].Add(Second[I])) return Fail(F,EFailure::NonFinite);
 ++C.Cells; InOut=C; F=EFailure::None;return true;
}
bool FinalizeMass(const FMoments& M, FMassProperties& Out,EFailure& F)
{
 if(M.Cells<=0||M.Cells>MaxCells) return Fail(F,EFailure::Capacity);
 FMassProperties C; C.MassKg=M.Mass.Total();C.VolumeM3=M.Volume.Total();
 if(!RuneRoomSI::Finite(C.MassKg)||!RuneRoomSI::Finite(C.VolumeM3)||C.MassKg<=0||C.VolumeM3<=0) return Fail(F,EFailure::InvalidMass);
 if(!VFinite(M.AnchorM)) return Fail(F,EFailure::NonFinite);
 for(int32 I=0;I<3;++I) if(!RuneRoomSI::Finite(M.First[I].Total())||!RuneRoomSI::Finite(M.Intrinsic[I].Total())||M.Intrinsic[I].Total()<=0) return Fail(F,EFailure::InvalidInput);
 for(int32 I=0;I<6;++I) if(!RuneRoomSI::Finite(M.Second[I].Total())) return Fail(F,EFailure::NonFinite);
 const FVector3d R(M.First[0].Total()/C.MassKg,M.First[1].Total()/C.MassKg,M.First[2].Total()/C.MassKg);
 C.COMLocalM=M.AnchorM+R;
 const double X=M.Second[0].Total()-C.MassKg*R.X*R.X,Y=M.Second[1].Total()-C.MassKg*R.Y*R.Y,Z=M.Second[2].Total()-C.MassKg*R.Z*R.Z;
 C.BodyInertia={Y+Z+M.Intrinsic[0].Total(),X+Z+M.Intrinsic[1].Total(),X+Y+M.Intrinsic[2].Total(),-M.Second[3].Total()+C.MassKg*R.X*R.Y,-M.Second[4].Total()+C.MassKg*R.X*R.Z,-M.Second[5].Total()+C.MassKg*R.Y*R.Z};
 if(!ValidateMass(C,F)) return false;
 Out=C;F=EFailure::None;return true;
}
bool ValidateMass(const FMassProperties& M,EFailure& F)
{
 if(!RuneRoomSI::Finite(M.MassKg)||!RuneRoomSI::Finite(M.VolumeM3)||!VFinite(M.COMLocalM)) return Fail(F,EFailure::NonFinite);
 if(M.MassKg<=0||M.VolumeM3<=0) return Fail(F,EFailure::InvalidMass);
 FCholesky C;return Factor(M.BodyInertia,C,F);
}
bool SolveSPD(const FTensor& T,const FVector3d& RHS,FVector3d& Out,EFailure& F)
{
 if(!VFinite(RHS)) return Fail(F,EFailure::NonFinite);
 FCholesky H;if(!Factor(T,H,F)) return false;
 const FVector3d C=H.Solve(RHS/H.Scale);if(!VFinite(C)) return Fail(F,EFailure::NonFinite);
 const FVector3d Residual=T.Apply(C)-RHS;
 const double ResidualNorm=Residual.Size(), RHSNorm=RHS.Size();
 if(!VFinite(Residual)||!RuneRoomSI::Finite(ResidualNorm)||!RuneRoomSI::Finite(RHSNorm)||ResidualNorm>1.e-10*FMath::Max(1.0,RHSNorm)) return Fail(F,EFailure::Conditioning);
 Out=C;F=EFailure::None;return true;
}
bool RotateTensor(const FTensor& T,const FQuat4d& Q,FTensor& Out,EFailure& F)
{
 FCholesky H;if(!Factor(T,H,F)) return false;
 if(!QValid(Q)) return Fail(F,EFailure::InvalidQuaternion);
 const FVector3d X=Q.UnrotateVector(FVector3d(1,0,0)),Y=Q.UnrotateVector(FVector3d(0,1,0)),Z=Q.UnrotateVector(FVector3d(0,0,1));
 const FTensor C={FVector3d::DotProduct(X,T.Apply(X)),FVector3d::DotProduct(Y,T.Apply(Y)),FVector3d::DotProduct(Z,T.Apply(Z)),FVector3d::DotProduct(X,T.Apply(Y)),FVector3d::DotProduct(X,T.Apply(Z)),FVector3d::DotProduct(Y,T.Apply(Z))};
 if(!Factor(C,H,F)) return false;
 Out=C;F=EFailure::None;return true;
}
bool Omega(const FMassProperties& M,const FState& S,FVector3d& Out,EFailure& F)
{
 if(!ValidateMass(M,F)||!SValid(S,F)) return false;
 FVector3d Body;if(!SolveSPD(M.BodyInertia,S.QBodyToWorld.UnrotateVector(S.AngularMomentumWorld),Body,F)) return false;
 const FVector3d C=S.QBodyToWorld.RotateVector(Body);if(!VFinite(C)) return Fail(F,EFailure::NonFinite);
 Out=C;F=EFailure::None;return true;
}
bool Energy(const FMassProperties& M,const FState& S,const FVector3d& G,FEnergy& Out,EFailure& F)
{
 if(!VFinite(G)) return Fail(F,EFailure::NonFinite);
 FVector3d W;if(!Omega(M,S,W,F)) return false;
 FEnergy C;C.TranslationJ=0.5*M.MassKg*S.VelocityMs.SizeSquared();C.SpinJ=0.5*FVector3d::DotProduct(W,S.AngularMomentumWorld);C.PotentialJ=-M.MassKg*FVector3d::DotProduct(G,S.COMWorldM);
 if(!RuneRoomSI::Finite(C.MechanicalJ())||!RuneRoomSI::Finite(C.TranslationJ)||!RuneRoomSI::Finite(C.SpinJ)||!RuneRoomSI::Finite(C.PotentialJ)||C.SpinJ<0) return Fail(F,EFailure::NonFinite);
 Out=C;F=EFailure::None;return true;
}
bool ApplyImpulse(const FMassProperties& M,const FState& Before,const FVector3d& Point,const FVector3d& J,FState& Out,double& Work,EFailure& F)
{
 if(!VFinite(Point)||!VFinite(J)) return Fail(F,EFailure::NonFinite);
 FEnergy A,B;if(!Energy(M,Before,FVector3d::ZeroVector,A,F)) return false;
 FState C=Before;C.VelocityMs+=J/M.MassKg;C.AngularMomentumWorld+=FVector3d::CrossProduct(Point-Before.COMWorldM,J);
 if(!Energy(M,C,FVector3d::ZeroVector,B,F)) return false;
 const double Delta=B.MechanicalJ()-A.MechanicalJ();if(!RuneRoomSI::Finite(Delta)) return Fail(F,EFailure::NonFinite);
 Out=C;Work=Delta;F=EFailure::None;return true;
}
bool AdvanceFree(const FMassProperties& M,const FState& Before,const FVector3d& G,double Dt,FState& Out,EFailure& F)
{
 if(!VFinite(G)||!RuneRoomSI::Finite(Dt)) return Fail(F,EFailure::NonFinite);
 if(Dt<=0||Dt>RuneRoomSI::Step) return Fail(F,EFailure::InvalidInput);
 FEnergy A,B;FVector3d W;if(!Energy(M,Before,G,A,F)||!Omega(M,Before,W,F)) return false;
 // Body angular-momentum implicit midpoint + Cayley rotation: preserves the
 // quadratic Euler-top energy without projecting L or kinetic energy.
 const FVector3d L0=Before.QBodyToWorld.UnrotateVector(Before.AngularMomentumWorld);
 FVector3d MidL=L0,BodyW;
 bool Converged=false;
 FVector3d InvColumns[3];
 for(int32 J=0;J<3;++J) { FVector3d Basis=FVector3d::ZeroVector;Basis[J]=1;if(!SolveSPD(M.BodyInertia,Basis,InvColumns[J],F)) return false; }
 for(int32 I=0;I<MidpointIterations;++I)
 {
  if(!SolveSPD(M.BodyInertia,MidL,BodyW,F)) return false;
  const FVector3d Residual=MidL-L0-FVector3d::CrossProduct(MidL,BodyW)*(0.5*Dt);
  const double Norm=Residual.Size();if(!RuneRoomSI::Finite(Norm)) return Fail(F,EFailure::NonFinite);
  if(Norm<=1.e-12*FMath::Max(1.0,MidL.Size())) { Converged=true;continue; }
  FVector3d Columns[3];
  for(int32 J=0;J<3;++J) { FVector3d Basis=FVector3d::ZeroVector;Basis[J]=1;Columns[J]=Basis-(FVector3d::CrossProduct(Basis,BodyW)+FVector3d::CrossProduct(MidL,InvColumns[J]))*(0.5*Dt); }
  FVector3d Correction;if(!SolveLinear3(Columns,Residual,Correction)) return Fail(F,EFailure::Conditioning);
  bool Accepted=false;double Alpha=1;
  for(int32 Search=0;Search<MidpointLineSearch;++Search)
  {
   const FVector3d Trial=MidL-Correction*Alpha;FVector3d TrialW;
   if(!SolveSPD(M.BodyInertia,Trial,TrialW,F)) return false;
   const double TrialNorm=(Trial-L0-FVector3d::CrossProduct(Trial,TrialW)*(0.5*Dt)).Size();
   if(RuneRoomSI::Finite(TrialNorm)&&TrialNorm<Norm) { MidL=Trial;Accepted=true;break; }
   Alpha*=0.5;
  }
  if(!Accepted) return Fail(F,EFailure::Convergence);
 }
 if(!Converged) return Fail(F,EFailure::Convergence);
 if(!SolveSPD(M.BodyInertia,MidL,BodyW,F)) return false;
 const FVector3d Cayley=BodyW*(0.5*Dt);
 FQuat4d Increment(Cayley.X,Cayley.Y,Cayley.Z,1);
 if(!Normalize(Increment)) return Fail(F,EFailure::InvalidQuaternion);
 FState C=Before;C.QBodyToWorld=Before.QBodyToWorld*Increment;
 if(!Normalize(C.QBodyToWorld)) return Fail(F,EFailure::InvalidQuaternion);
 C.COMWorldM+=Before.VelocityMs*Dt+G*(0.5*Dt*Dt);C.VelocityMs+=G*Dt;
 if(!Energy(M,C,G,B,F)) return false;
 // Local angular truncation guard is stricter than the operation energy gate; no projection.
 if(FMath::Abs(B.SpinJ-A.SpinJ)>1.e-10*FMath::Max(1.0,A.SpinJ)) return Fail(F,EFailure::Convergence);
 if(!RuneRoomSI::IncrementalEnergyValid(B.MechanicalJ()-A.MechanicalJ(),FMath::Max(FMath::Abs(A.MechanicalJ()),FMath::Abs(B.MechanicalJ())))) return Fail(F,EFailure::Conservation);
 Out=C;F=EFailure::None;return true;
}
bool Aggregate(const FBody* Bodies,int32 Count,const FVector3d& Reference,const FVector3d& G,FConservation& Out,EFailure& F)
{
 if(Count<=0||Count>MaxBodies||!Bodies) return Fail(F,EFailure::Capacity);
 if(!VFinite(Reference)||!VFinite(G)) return Fail(F,EFailure::NonFinite);
 FSum Mass,First[3],P[3],L[3],I[6],K[3];
 for(int32 N=0;N<Count;++N)
 {
  const FBody& B=Bodies[N];FEnergy E;FTensor T;
  if(!Energy(B.Mass,B.State,G,E,F)||!RotateTensor(B.Mass.BodyInertia,B.State.QBodyToWorld,T,F)) return false;
  const double M=B.Mass.MassKg;const FVector3d R=B.State.COMWorldM-Reference, Momentum=M*B.State.VelocityMs,Angular=B.State.AngularMomentumWorld+FVector3d::CrossProduct(R,Momentum),FirstM=M*R;
  const double TV[]={T.XX+M*(R.Y*R.Y+R.Z*R.Z),T.YY+M*(R.X*R.X+R.Z*R.Z),T.ZZ+M*(R.X*R.X+R.Y*R.Y),T.XY-M*R.X*R.Y,T.XZ-M*R.X*R.Z,T.YZ-M*R.Y*R.Z};
  const double EV[]={E.TranslationJ,E.SpinJ,E.PotentialJ};
  if(!Mass.Add(M)) return Fail(F,EFailure::NonFinite);
  for(int32 J=0;J<3;++J) if(!First[J].Add(FirstM[J])||!P[J].Add(Momentum[J])||!L[J].Add(Angular[J])||!K[J].Add(EV[J])) return Fail(F,EFailure::NonFinite);
  for(int32 J=0;J<6;++J) if(!I[J].Add(TV[J])) return Fail(F,EFailure::NonFinite);
 }
 FConservation C;C.MassKg=Mass.Total();C.COMWorldM=Reference+FVector3d(First[0].Total(),First[1].Total(),First[2].Total())/C.MassKg;C.Momentum=FVector3d(P[0].Total(),P[1].Total(),P[2].Total());C.AngularAboutReference=FVector3d(L[0].Total(),L[1].Total(),L[2].Total());C.InertiaAboutReference={I[0].Total(),I[1].Total(),I[2].Total(),I[3].Total(),I[4].Total(),I[5].Total()};C.Energy={K[0].Total(),K[1].Total(),K[2].Total()};
 if(!VFinite(C.COMWorldM)||!VFinite(C.Momentum)||!VFinite(C.AngularAboutReference)||!TFinite(C.InertiaAboutReference)||!RuneRoomSI::Finite(C.Energy.MechanicalJ())) return Fail(F,EFailure::NonFinite);
 Out=C;F=EFailure::None;return true;
}
bool ValidateTransfer(const FBody& Parent,const FBody* Children,int32 NC,const FBody* Residuals,int32 NR,const FChannels& Ch,const FVector3d& Reference,const FVector3d& G,FTransferDiagnostics& Out,EFailure& F)
{
 if(NC<=0||NC>MaxBodies||NR<0||NR>MaxBodies-NC||!Children||(NR>0&&!Residuals)) return Fail(F,EFailure::Capacity);
 const double Values[]={Ch.ThermalDeltaJ,Ch.FractureJ,Ch.LossJ,Ch.MagicJ,Ch.ExternalJ,Ch.ConstraintJ};
 for(double V:Values) if(!RuneRoomSI::Finite(V)) return Fail(F,EFailure::NonFinite);
 if(Ch.FractureJ<0||Ch.LossJ<0) return Fail(F,EFailure::InvalidInput);
 FBody Complete[MaxBodies];for(int32 I=0;I<NC;++I) Complete[I]=Children[I];for(int32 I=0;I<NR;++I) Complete[NC+I]=Residuals[I];
 // Use parent COM/comoving frame for partition invariants; arbitrary common
 // velocity and world reference cannot widen operation authorization gates.
 if(!SValid(Parent.State,F)) return false;
 FBody LocalParent=Parent;LocalParent.State.COMWorldM=FVector3d::ZeroVector;LocalParent.State.VelocityMs=FVector3d::ZeroVector;
 for(int32 I=0;I<NC+NR;++I) { Complete[I].State.COMWorldM-=Parent.State.COMWorldM;Complete[I].State.VelocityMs-=Parent.State.VelocityMs; }
 if(!VFinite(Reference)) return Fail(F,EFailure::NonFinite);
 FConservation A,B;if(!Aggregate(&LocalParent,1,FVector3d::ZeroVector,G,A,F)||!Aggregate(Complete,NC+NR,FVector3d::ZeroVector,G,B,F)) return false;
 FTransferDiagnostics D;D.MassResidual=FMath::Abs(B.MassKg-A.MassKg);D.COMResidual=(B.COMWorldM-A.COMWorldM).Size();D.MomentumResidual=(B.Momentum-A.Momentum).Size();D.AngularResidual=(B.AngularAboutReference-A.AngularAboutReference).Size();D.InertiaResidual=TensorNorm(TensorDifference(B.InertiaAboutReference,A.InertiaAboutReference));
 FVector3d ParentW;if(!Omega(Parent.Mass,Parent.State,ParentW,F)) return false;
 FSum Delta,Activity;
 const FTensor TensorDelta=TensorDifference(B.InertiaAboutReference,A.InertiaAboutReference);
 const double PartitionDelta=0.5*FVector3d::DotProduct(ParentW,TensorDelta.Apply(ParentW))-B.MassKg*FVector3d::DotProduct(G,B.COMWorldM);
 if(!Delta.Add(PartitionDelta)||!Activity.Add(FMath::Abs(PartitionDelta))) return Fail(F,EFailure::NonFinite);
 for(int32 I=0;I<NC+NR;++I)
 {
  const FBody& C=Complete[I];FTensor World;if(!RotateTensor(C.Mass.BodyInertia,C.State.QBodyToWorld,World,F)) return false;
  const FVector3d BaseV=FVector3d::CrossProduct(ParentW,C.State.COMWorldM),DV=C.State.VelocityMs-BaseV;
  const FVector3d DL=C.State.AngularMomentumWorld-World.Apply(ParentW);FVector3d DW;
  if(!SolveSPD(World,DL,DW,F)) return false;
  const double Change=C.Mass.MassKg*FVector3d::DotProduct(DV,BaseV+DV*0.5)+FVector3d::DotProduct(DL,ParentW+DW*0.5);
  if(!Delta.Add(Change)||!Activity.Add(FMath::Abs(Change))) return Fail(F,EFailure::NonFinite);
 }
 const double MechanicalDelta=Delta.Total();
 double Sources[3]={Ch.MagicJ,Ch.ExternalJ,Ch.ConstraintJ};
 for(int32 I=1;I<3;++I)
 {
  const double V=Sources[I];int32 J=I;
  while(J>0&&(FMath::Abs(Sources[J-1])>FMath::Abs(V)||(FMath::Abs(Sources[J-1])==FMath::Abs(V)&&Sources[J-1]>V))) { Sources[J]=Sources[J-1];--J; }
  Sources[J]=V;
 }
 FSum NetSources;for(double V:Sources) if(!NetSources.Add(V)) return Fail(F,EFailure::NonFinite);
 const double SignedFunding=NetSources.Total(),Funding=FMath::Max(0.0,SignedFunding);
 FSum Balance;
 const double BalanceTerms[]={Delta.Value,Delta.Correction,Ch.ThermalDeltaJ,Ch.FractureJ,Ch.LossJ,-NetSources.Value,-NetSources.Correction};
 for(double V:BalanceTerms) if(!Balance.Add(V)) return Fail(F,EFailure::NonFinite);
 D.EnergyResidualJ=Balance.Total();
 FSum Creation;
 if(!Creation.Add(Ch.FractureJ)||!Creation.Add(FMath::Max(0.0,MechanicalDelta))) return Fail(F,EFailure::NonFinite);
 const double Required=Creation.Total();
 const double ActivityTerms[]={FMath::Abs(Ch.ThermalDeltaJ),Ch.FractureJ,Ch.LossJ,Funding};
 for(double V:ActivityTerms) if(!Activity.Add(V)) return Fail(F,EFailure::NonFinite);
 const double Affected=Activity.Total();
 const double CreationScale=FMath::Min(Affected,FMath::Max(Required,Funding));
 FSum Deficit;
 if(!Deficit.Add(Creation.Value)||!Deficit.Add(Creation.Correction)) return Fail(F,EFailure::NonFinite);
 if(SignedFunding>0&&(!Deficit.Add(-NetSources.Value)||!Deficit.Add(-NetSources.Correction))) return Fail(F,EFailure::NonFinite);
 if(!RuneRoomSI::Finite(Required)||!RuneRoomSI::Finite(SignedFunding)||!RuneRoomSI::Finite(Funding)||!RuneRoomSI::Finite(CreationScale)) return Fail(F,EFailure::NonFinite);
 if(Deficit.Total()>0.01+1.e-8*CreationScale) return Fail(F,EFailure::UnfundedWork);
 if(!RuneRoomSI::Finite(D.MassResidual)||!RuneRoomSI::Finite(D.COMResidual)||!RuneRoomSI::Finite(D.MomentumResidual)||!RuneRoomSI::Finite(D.AngularResidual)||!RuneRoomSI::Finite(D.InertiaResidual)||!RuneRoomSI::Finite(D.EnergyResidualJ)||!RuneRoomSI::Finite(Affected)) return Fail(F,EFailure::NonFinite);
 if(D.MassResidual>1.e-9+1.e-8*FMath::Max(A.MassKg,B.MassKg)||D.COMResidual>1.e-7+1.e-8*FMath::Max(A.COMWorldM.Size(),B.COMWorldM.Size())||D.MomentumResidual>1.e-8+1.e-6*FMath::Max(A.Momentum.Size(),B.Momentum.Size())||D.AngularResidual>1.e-8+1.e-6*FMath::Max(A.AngularAboutReference.Size(),B.AngularAboutReference.Size())||D.InertiaResidual>1.e-8+1.e-6*FMath::Max(TensorNorm(A.InertiaAboutReference),TensorNorm(B.InertiaAboutReference))) return Fail(F,EFailure::Conservation);
 if(FMath::Abs(D.EnergyResidualJ)>0.01+1.e-8*Affected||!RuneRoomSI::IncrementalEnergyValid(D.EnergyResidualJ,Affected)) return Fail(F,EFailure::Conservation);
 Out=D;F=EFailure::None;return true;
}
}
