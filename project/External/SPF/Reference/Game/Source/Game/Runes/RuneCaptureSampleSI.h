#pragma once
#include "RuneAggregateSI.h"
#include <array>

namespace RuneCaptureSI {
// Convert one physics-thread sample. Principal inertia is kg cm^2, positions
// and linear velocity are cm and cm/s; angular velocity is world rad/s.
// Columns are the world axes of the principal (rotation-of-mass) frame.
struct FMotionSample {
 double MassKg=0;
 RuneAggregateSI::FVector COMCm, VelocityCmS, AngularRadS, PrincipalKgCm2;
 std::array<RuneAggregateSI::FVector,3> Axes{};
};
inline bool ConvertMotion(const FMotionSample& S,const RuneAggregateSI::FBody& Authored,
 RuneAggregateSI::FBody& Out) {
 using namespace RuneAggregateSI;
 if (!Finite(S.MassKg) || S.MassKg<=0 || S.MassKg!=Authored.MassKg ||
     !Finite(S.COMCm) || !Finite(S.VelocityCmS) || !Finite(S.AngularRadS) ||
     !Finite(S.PrincipalKgCm2) || S.PrincipalKgCm2.X<=0 ||
     S.PrincipalKgCm2.Y<=0 || S.PrincipalKgCm2.Z<=0) return false;
 for (std::size_t I=0;I<3;++I) {
  if (!Finite(S.Axes[I]) || std::abs(Dot(S.Axes[I],S.Axes[I])-1)>1e-10) return false;
  for (std::size_t J=0;J<I;++J) if (std::abs(Dot(S.Axes[I],S.Axes[J]))>1e-10) return false;
 }
 if (Dot(Cross(S.Axes[0],S.Axes[1]),S.Axes[2])<1-1e-10) return false;
 FBody B=Authored;
 B.COM=S.COMCm*.01; B.Momentum=S.VelocityCmS*(.01*S.MassKg);
 const double D[]={S.PrincipalKgCm2.X*.0001,S.PrincipalKgCm2.Y*.0001,S.PrincipalKgCm2.Z*.0001};
 B.Inertia={};
 for (std::size_t I=0;I<3;++I) {
  const auto A=S.Axes[I]; const double V=D[I];
  B.Inertia.XX+=V*A.X*A.X; B.Inertia.YY+=V*A.Y*A.Y; B.Inertia.ZZ+=V*A.Z*A.Z;
  B.Inertia.XY+=V*A.X*A.Y; B.Inertia.XZ+=V*A.X*A.Z; B.Inertia.YZ+=V*A.Y*A.Z;
 }
 B.Spin=B.Inertia.Apply(S.AngularRadS);
 double K=0;
 if (!Kinetic(B,K)) return false;
 Out=B; return true;
}
}
