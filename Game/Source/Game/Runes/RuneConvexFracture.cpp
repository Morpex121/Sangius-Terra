#include "RuneConvexFracture.h"

namespace RuneConvexFracture
{
static bool Finite(const FVector& P) { return !P.ContainsNaN() && FMath::IsFinite(P.X) && FMath::IsFinite(P.Y) && FMath::IsFinite(P.Z); }
static int32 Weld(TArray<FVector>& Points, const FVector& P)
{
 for (int32 I=0; I<Points.Num(); ++I) if (Points[I].Equals(P,ToleranceCm)) return I;
 return Points.Add(P);
}
bool Validate(FSolid& S, FString& Reason)
{
 S.VolumeCm3=0; S.CentroidCm=FVector::ZeroVector;
 if(S.Faces.Num()<4 || S.Faces.Num()>4096) { Reason=TEXT("Unsupported triangle count"); return false; }
 TArray<FVector> Points; TMap<uint64,int32> Counts, Orientation;
 for(const FTriangle& T:S.Faces)
 {
  int32 Id[3];
  for(int32 I=0;I<3;++I)
  {
   if(!Finite(T.V[I].Position) || !Finite(T.V[I].Normal) || T.V[I].UV.ContainsNaN()) { Reason=TEXT("Nonfinite vertex"); return false; }
   Id[I]=Weld(Points,T.V[I].Position);
  }
  const FVector Cross=FVector::CrossProduct(T.V[1].Position-T.V[0].Position,T.V[2].Position-T.V[0].Position);
  if(Cross.Size()<=ToleranceCm*ToleranceCm) { Reason=TEXT("Zero area triangle"); return false; }
  const double TetraVolume=FVector::DotProduct(T.V[0].Position,FVector::CrossProduct(T.V[1].Position,T.V[2].Position))/6.;
  S.VolumeCm3+=TetraVolume;
  S.CentroidCm+=(T.V[0].Position+T.V[1].Position+T.V[2].Position)*(TetraVolume*.25);
  for(int32 I=0;I<3;++I)
  {
   const int32 A=Id[I],B=Id[(I+1)%3];
   const uint64 Key=(uint64(FMath::Min(A,B))<<32)|uint32(FMath::Max(A,B));
   ++Counts.FindOrAdd(Key); Orientation.FindOrAdd(Key)+=A<B?1:-1;
  }
 }
 for(const auto& E:Counts) if(E.Value!=2 || Orientation.FindChecked(E.Key)!=0) { Reason=TEXT("Open/nonmanifold/inconsistent winding"); return false; }
 if(!FMath::IsFinite(S.VolumeCm3) || S.VolumeCm3<=ToleranceCm*ToleranceCm*ToleranceCm) { Reason=TEXT("Nonpositive volume/winding"); return false; }
 S.CentroidCm/=S.VolumeCm3;
 if(!Finite(S.CentroidCm)) { Reason=TEXT("Invalid centroid"); return false; }
 for(const FTriangle& T:S.Faces)
 {
  const FVector N=FVector::CrossProduct(T.V[1].Position-T.V[0].Position,T.V[2].Position-T.V[0].Position).GetSafeNormal();
  for(const FVector& P:Points) if(FVector::DotProduct(N,P-T.V[0].Position)>ToleranceCm) { Reason=TEXT("Nonconvex source"); return false; }
 }
 return true;
}
static FVertex Interpolate(const FVertex& A,const FVertex& B,double T)
{
 return {FMath::Lerp(A.Position,B.Position,T),FMath::Lerp(A.Normal,B.Normal,T).GetSafeNormal(),FMath::Lerp(A.UV,B.UV,T)};
}
static void ClipSide(const FSolid& Source,const FVector& N,double D,int32 Slot,FSolid& Out)
{
 TArray<FVector> Boundary;
 for(const FTriangle& T:Source.Faces)
 {
  TArray<FVertex> Polygon;
  for(int32 I=0;I<3;++I)
  {
   const FVertex& A=T.V[I]; const FVertex& B=T.V[(I+1)%3];
   const double DA=FVector::DotProduct(N,A.Position)-D, DB=FVector::DotProduct(N,B.Position)-D;
   if(DA<=0) Polygon.Add(A);
   if((DA<0 && DB>0)||(DA>0 && DB<0)) Polygon.Add(Interpolate(A,B,DA/(DA-DB)));
  }
  for(const FVertex& V:Polygon) if(FMath::Abs(FVector::DotProduct(N,V.Position)-D)<=ToleranceCm) Weld(Boundary,V.Position);
  for(int32 I=1;I+1<Polygon.Num();++I)
  {
   FTriangle Face={{Polygon[0],Polygon[I],Polygon[I+1]},T.Material};
   if(FVector::CrossProduct(Face.V[1].Position-Face.V[0].Position,Face.V[2].Position-Face.V[0].Position).Size()>ToleranceCm*ToleranceCm) Out.Faces.Add(Face);
  }
 }
 if(Boundary.Num()<3) return;
 FVector Centre=FVector::ZeroVector; for(const FVector& P:Boundary) Centre+=P; Centre/=Boundary.Num();
 FVector U,V; N.FindBestAxisVectors(U,V);
 // Ensure U cross V agrees with the outward cap normal.
 if(FVector::DotProduct(FVector::CrossProduct(U,V),N)<0) V=-V;
 Boundary.Sort([&](const FVector& A,const FVector& B){ return FMath::Atan2(FVector::DotProduct(A-Centre,V),FVector::DotProduct(A-Centre,U))<FMath::Atan2(FVector::DotProduct(B-Centre,V),FVector::DotProduct(B-Centre,U)); });
 auto Vertex=[&](const FVector& P)->FVertex { return {P,N,FVector2D(FVector::DotProduct(P-Centre,U),FVector::DotProduct(P-Centre,V))*.01}; };
 for(int32 I=0;I<Boundary.Num();++I) Out.Faces.Add({{Vertex(Centre),Vertex(Boundary[I]),Vertex(Boundary[(I+1)%Boundary.Num()])},Slot});
}
bool Split(const FSolid& Source,const FVector& N,double D,int32 Slot,FSolid& A,FSolid& B,FString& Reason)
{
 A=FSolid(); B=FSolid(); FSolid Checked=Source;
 if(!Finite(N) || !FMath::IsFinite(D) || FMath::Abs(N.SizeSquared()-1)>1.e-6 || Slot<0 || !Validate(Checked,Reason)) { if(Reason.IsEmpty()) Reason=TEXT("Invalid plane"); return false; }
 ClipSide(Checked,N,D,Slot,A); ClipSide(Checked,-N,-D,Slot,B);
 if(!Validate(A,Reason)||!Validate(B,Reason)||FMath::Abs(A.VolumeCm3+B.VolumeCm3-Checked.VolumeCm3)>Checked.VolumeCm3*1.e-5)
 { A=FSolid(); B=FSolid(); if(Reason.IsEmpty()) Reason=TEXT("Partition tolerance exceeded"); return false; }
 return true;
}
}
