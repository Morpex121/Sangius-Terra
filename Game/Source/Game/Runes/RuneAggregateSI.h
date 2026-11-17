#pragma once
#include <cmath>
#include <cstddef>
#include <algorithm>
#include <cstdint>
#include "../Materials/MaterialProfile.h"

namespace RuneAggregateSI
{
 struct FVector { double X=0, Y=0, Z=0; };
 inline FVector operator+(FVector A, FVector B) { return {A.X+B.X,A.Y+B.Y,A.Z+B.Z}; }
 inline FVector operator-(FVector A, FVector B) { return {A.X-B.X,A.Y-B.Y,A.Z-B.Z}; }
 inline FVector operator*(FVector A, double S) { return {A.X*S,A.Y*S,A.Z*S}; }
 inline double Dot(FVector A, FVector B) { return A.X*B.X+A.Y*B.Y+A.Z*B.Z; }
 inline FVector Cross(FVector A, FVector B) { return {A.Y*B.Z-A.Z*B.Y,A.Z*B.X-A.X*B.Z,A.X*B.Y-A.Y*B.X}; }
 inline bool Finite(double X) { return std::isfinite(X); }
 inline bool Finite(FVector V) { return Finite(V.X)&&Finite(V.Y)&&Finite(V.Z); }
 // World-axis inertia about COM, kg m^2; spin is world-axis intrinsic L, kg m^2/s.
 struct FTensor
 {
  double XX=0, YY=0, ZZ=0, XY=0, XZ=0, YZ=0;
  FVector Apply(FVector V) const { return {XX*V.X+XY*V.Y+XZ*V.Z,XY*V.X+YY*V.Y+YZ*V.Z,XZ*V.X+YZ*V.Y+ZZ*V.Z}; }
 };
 inline bool SolveRaw(const FTensor& I, FVector L, FVector& Out)
 {
  if (!Finite(I.XX)||!Finite(I.YY)||!Finite(I.ZZ)||!Finite(I.XY)||!Finite(I.XZ)||!Finite(I.YZ)||!Finite(L)||I.XX<=0) return false;
  const double Scale=std::max({I.XX,I.YY,I.ZZ});
  // Supported numerical domain: reject nearly singular pivots rather than invent spin energy.
  if (I.XX<=Scale*1e-12) return false;
  const double A=std::sqrt(I.XX), B=I.XY/A, C=I.XZ/A, D2=I.YY-B*B;
  if (!Finite(D2)||D2<=Scale*1e-12) return false;
  const double D=std::sqrt(D2), E=(I.YZ-B*C)/D, F2=I.ZZ-C*C-E*E;
  if (!Finite(F2)||F2<=Scale*1e-12) return false;
  const double F=std::sqrt(F2), U=L.X/A, V=(L.Y-B*U)/D, W=(L.Z-C*U-E*V)/F;
  FVector R; R.Z=W/F; R.Y=(V-E*R.Z)/D; R.X=(U-B*R.Y-C*R.Z)/A;
  if (!Finite(R)) return false;
  Out=R; return true;
 }

 constexpr double MaxCondition = 1.e10;
 inline bool Solve(const FTensor& I, FVector L, FVector& Out)
 {
  const double Scale=std::max({std::abs(I.XX),std::abs(I.YY),std::abs(I.ZZ),std::abs(I.XY),std::abs(I.XZ),std::abs(I.YZ)});
  if (!Finite(Scale)||Scale<=0||!Finite(L)) return false;
  FTensor A={I.XX/Scale,I.YY/Scale,I.ZZ/Scale,I.XY/Scale,I.XZ/Scale,I.YZ/Scale};
  FVector Columns[3];
  if (!SolveRaw(A,{1,0,0},Columns[0])||!SolveRaw(A,{0,1,0},Columns[1])||!SolveRaw(A,{0,0,1},Columns[2])) return false;
  const double Norm=std::max({std::abs(A.XX)+std::abs(A.XY)+std::abs(A.XZ),std::abs(A.XY)+std::abs(A.YY)+std::abs(A.YZ),std::abs(A.XZ)+std::abs(A.YZ)+std::abs(A.ZZ)});
  const double InverseNorm=std::max({std::abs(Columns[0].X)+std::abs(Columns[1].X)+std::abs(Columns[2].X),std::abs(Columns[0].Y)+std::abs(Columns[1].Y)+std::abs(Columns[2].Y),std::abs(Columns[0].Z)+std::abs(Columns[1].Z)+std::abs(Columns[2].Z)});
  if (!Finite(InverseNorm)||Norm*InverseNorm>MaxCondition) return false;
  const FVector RHS=L*(1/Scale);
  FVector Candidate;
  if (!Finite(RHS)||!SolveRaw(A,RHS,Candidate)) return false;
  const FVector Error=A.Apply(Candidate)-RHS;
  const double Residual=std::hypot(Error.X,Error.Y,Error.Z);
  const double Bound=1.e-12*(Norm*std::hypot(Candidate.X,Candidate.Y,Candidate.Z)+std::hypot(RHS.X,RHS.Y,RHS.Z));
  if (!Finite(Residual)||!Finite(Bound)||Residual>Bound) return false;
  Out=Candidate; return true;
 }
 // COM is world metres; P is kg m/s; Spin is intrinsic world-axis angular momentum.
 // UnresolvedJ is non-rigid kinetic energy, never InternalJ. No heat/capture operation exists here.
 struct FBody { std::uint32_t MaterialId=0; double MassKg=0, VolumeM3=0, InternalJ=0, UnresolvedJ=0; FVector COM, Momentum, Spin; FTensor Inertia; FMaterialProfile Material; };
 struct FAggregate { FBody Body; FVector OriginM, AngularAboutOrigin; double KineticJ=0; };
 // Returns equivalent rigid kinetic energy only; total kinetic = this + UnresolvedJ.
 inline bool Kinetic(const FBody& B, double& Out)
 {
  FVector W;
  if (B.MaterialId==0||!Finite(B.UnresolvedJ)||B.UnresolvedJ<0||!Finite(B.MassKg)||B.MassKg<=0||!Finite(B.VolumeM3)||B.VolumeM3<=0||!Finite(B.InternalJ)||B.InternalJ<0||!Finite(B.COM)||!Finite(B.Momentum)||!Solve(B.Inertia,B.Spin,W)) return false;
  const double SpeedNorm=std::hypot(B.Momentum.X,B.Momentum.Y,B.Momentum.Z)/std::sqrt(B.MassKg);
  const double K=0.5*SpeedNorm*SpeedNorm+Dot(B.Spin,W)/2;
  if (!Finite(K)||K<0) return false;
  Out=K; return true;
 }
 // Bookkeeping union, not a rigid weld: K includes relative motion, not K of the equivalent tensor.
 inline bool Combine(const FBody* Bodies, std::size_t Count, FVector Origin, FAggregate& Out)
 {
  if (!Bodies||Count==0||Count>128||!Finite(Origin)) return false;
  FAggregate R; R.OriginM=Origin; R.Body.MaterialId=Bodies[0].MaterialId;
  const FVector Anchor=Bodies[0].COM;
  FVector First;
  const FVector VelocityAnchor=Bodies[0].Momentum*(1/Bodies[0].MassKg);
  FVector RelativeP;
  double RelativeK=0;
  for (std::size_t N=0; N<Count; ++N)
  {
   const FBody& B=Bodies[N]; double K;
   if (B.MaterialId!=R.Body.MaterialId||!Kinetic(B,K)) return false;
   const FVector Q=(B.Momentum*(1/B.MassKg)-VelocityAnchor)*B.MassKg;
   FVector W; if (!Solve(B.Inertia,B.Spin,W)) return false;
   RelativeP=RelativeP+Q;
   RelativeK+=0.5*Dot(Q,Q)/B.MassKg+0.5*Dot(B.Spin,W)+B.UnresolvedJ;
   R.Body.MassKg+=B.MassKg; R.Body.VolumeM3+=B.VolumeM3; R.Body.InternalJ+=B.InternalJ;
   First=First+(B.COM-Anchor)*B.MassKg; R.Body.Momentum=R.Body.Momentum+B.Momentum; R.KineticJ+=K+B.UnresolvedJ;
  }
  const FVector Offset=First*(1/R.Body.MassKg);
  R.Body.COM=Anchor+Offset;
  for (std::size_t N=0; N<Count; ++N)
  {
   const FBody& B=Bodies[N]; const FVector D=(B.COM-Anchor)-Offset; const double M=B.MassKg;
   R.Body.Spin=R.Body.Spin+B.Spin+Cross(D,(B.Momentum*(1/B.MassKg)-VelocityAnchor)*M);
   FTensor& I=R.Body.Inertia;
   I.XX+=B.Inertia.XX+M*(D.Y*D.Y+D.Z*D.Z); I.YY+=B.Inertia.YY+M*(D.X*D.X+D.Z*D.Z); I.ZZ+=B.Inertia.ZZ+M*(D.X*D.X+D.Y*D.Y);
   I.XY+=B.Inertia.XY-M*D.X*D.Y; I.XZ+=B.Inertia.XZ-M*D.X*D.Z; I.YZ+=B.Inertia.YZ-M*D.Y*D.Z;
  }
  R.AngularAboutOrigin=R.Body.Spin+Cross((Anchor-Origin)+Offset,R.Body.Momentum);
  double Check;
  if (!Kinetic(R.Body,Check)||!Finite(R.KineticJ)||!Finite(R.AngularAboutOrigin)) return false;
  FVector Omega; if (!Solve(R.Body.Inertia,R.Body.Spin,Omega)) return false;
  const double RelativeRigid=0.5*Dot(RelativeP,RelativeP)/R.Body.MassKg+0.5*Dot(R.Body.Spin,Omega);
  const double Difference=RelativeK-RelativeRigid;
  const double Tolerance=128*2.2204460492503131e-16*std::max({1.0,RelativeK,RelativeRigid});
  if (!Finite(RelativeK)||!Finite(RelativeRigid)||!Finite(Difference)||Difference < -Tolerance) return false;
  R.Body.UnresolvedJ=std::max(0.0,Difference);
  Out=R; return true;
 }
 // kg unchanged; UE cm/s -> SI m/s, kg cm^2 -> kg m^2, N -> kg cm/s^2.
 inline FVector LengthUEToSI(FVector V) { return V*0.01; }
 inline FVector ForceSIToUE(FVector V) { return V*100; }
 inline FTensor InertiaUEToSI(FTensor I) { return {I.XX*1e-4,I.YY*1e-4,I.ZZ*1e-4,I.XY*1e-4,I.XZ*1e-4,I.YZ*1e-4}; }
 // Diagnostic only: NOT added to InternalJ by Combine (no double heating).
 inline bool RelativeTranslationJ(const FBody& A, const FBody& B, double& Out)
 {
  double KA,KB;
  if (!Kinetic(A,KA)||!Kinetic(B,KB)) return false;
  const FVector DV=A.Momentum*(1/A.MassKg)-B.Momentum*(1/B.MassKg);
  const double Small=std::min(A.MassKg,B.MassKg), Large=std::max(A.MassKg,B.MassKg);
  const double E=0.5*(Small/(1+Small/Large))*Dot(DV,DV);
  if (!Finite(E)||E<0) return false;
  Out=E; return true;
 }


 inline bool UniformBox(double DensityKgM3, FVector SizeM, std::uint32_t MaterialId, FBody& Out)
 {
  if (!Finite(DensityKgM3)||DensityKgM3<=0||!Finite(SizeM)||SizeM.X<=0||SizeM.Y<=0||SizeM.Z<=0||MaterialId==0) return false;
  FBody B; B.MaterialId=MaterialId;
  B.VolumeM3=SizeM.X*SizeM.Y*SizeM.Z; B.MassKg=DensityKgM3*B.VolumeM3;
  const double M=B.MassKg/12;
  B.Inertia={M*(SizeM.Y*SizeM.Y+SizeM.Z*SizeM.Z),M*(SizeM.X*SizeM.X+SizeM.Z*SizeM.Z),M*(SizeM.X*SizeM.X+SizeM.Y*SizeM.Y),0,0,0};
  double K;
  if (!Kinetic(B,K)) return false;
  Out=B; return true;
 }
 namespace Units
 {
  constexpr double CmPerM=100;
  inline FVector PositionToSI(FVector Cm) { return Cm*(1/CmPerM); }
  inline FVector VelocityToSI(FVector CmPerSecond) { return CmPerSecond*(1/CmPerM); }
  inline FVector MomentumToSI(FVector KgCmPerSecond) { return KgCmPerSecond*(1/CmPerM); }
  inline FVector AngularMomentumToSI(FVector KgCm2PerSecond) { return KgCm2PerSecond*1.e-4; }
  inline double VolumeToSI(double Cm3) { return Cm3*1.e-6; }
  inline FVector ForceToUE(FVector Newton) { return Newton*CmPerM; }
  inline FVector ImpulseToUE(FVector Ns) { return Ns*CmPerM; }
  inline FTensor InertiaToSI(FTensor KgCm2) { return {KgCm2.XX/10000,KgCm2.YY/10000,KgCm2.ZZ/10000,KgCm2.XY/10000,KgCm2.XZ/10000,KgCm2.YZ/10000}; }
 }
}

