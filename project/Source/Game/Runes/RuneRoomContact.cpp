#include "RuneRoomContact.h"

namespace RuneRoomContact
{
namespace
{
 bool Finite(const FVector3d& V)
 { return FMath::IsFinite(V.X)&&FMath::IsFinite(V.Y)&&FMath::IsFinite(V.Z); }
 bool Fail(EFailure& F,EFailure Reason) { F=Reason; return false; }
 double Dot(const FVector3d& A,const FVector3d& B) { return FVector3d::DotProduct(A,B); }
 FVector3d Cross(const FVector3d& A,const FVector3d& B) { return FVector3d::CrossProduct(A,B); }
 bool UnitQ(const FQuat4d& Q)
 { return FMath::IsFinite(Q.X)&&FMath::IsFinite(Q.Y)&&FMath::IsFinite(Q.Z)&&FMath::IsFinite(Q.W)&&FMath::Abs(Q.SizeSquared()-1)<=RuneRoomRigidBody::QuaternionTolerance; }
 bool Valid(const FWorldBox& B)
 {
  if(!Finite(B.Center)||!Finite(B.Half)||B.Half.X<=0||B.Half.Y<=0||B.Half.Z<=0) { return false; }
  for(int32 I=0;I<3;++I)
  {
   if(!Finite(B.Axis[I])||FMath::Abs(B.Axis[I].SizeSquared()-1)>1.e-8) { return false; }
   for(int32 J=0;J<I;++J) { if(FMath::Abs(Dot(B.Axis[I],B.Axis[J]))>1.e-8) { return false; } }
  }
  return Dot(Cross(B.Axis[0],B.Axis[1]),B.Axis[2])>0;
 }
 double Radius(const FWorldBox& B,const FVector3d& N)
 { return B.Half.X*FMath::Abs(Dot(B.Axis[0],N))+B.Half.Y*FMath::Abs(Dot(B.Axis[1],N))+B.Half.Z*FMath::Abs(Dot(B.Axis[2],N)); }
 FVector3d Corner(const FWorldBox& B,int32 Bits)
 {
  FVector3d P=B.Center;
  for(int32 I=0;I<3;++I) { P+=B.Axis[I]*B.Half[I]*((Bits&(1<<I))?1.0:-1.0); }
  return P;
 }
 bool Clip(const FVector3d* In,int32 Count,FVector3d* Out,int32& OutCount,const FVector3d& N,double D,FWork& W)
 {
  OutCount=0;
  if(Count==0) { return true; }
  FVector3d Prev=In[Count-1]; double DP=Dot(Prev,N)-D;
  for(int32 I=0;I<Count;++I)
  {
   ++W.ClipVisits;
   const FVector3d Current=In[I]; const double DC=Dot(Current,N)-D;
   if(!FMath::IsFinite(DC)||!FMath::IsFinite(DP)) { return false; }
   if((DC<=0)!=(DP<=0))
   {
    if(OutCount==8) { return false; }
    Out[OutCount++]=Prev+(Current-Prev)*(DP/(DP-DC));
   }
   if(DC<=0)
   {
    if(OutCount==8) { return false; }
    Out[OutCount++]=Current;
   }
   Prev=Current; DP=DC;
  }
  return true;
 }
 void Edge(const FWorldBox& B,int32 Axis,const FVector3d& N,FVector3d& P,FVector3d& Q)
 {
  FVector3d C=B.Center;
  for(int32 I=0;I<3;++I) { if(I!=Axis) { C+=B.Axis[I]*B.Half[I]*(Dot(B.Axis[I],N)>=0?1.0:-1.0); } }
  P=C-B.Axis[Axis]*B.Half[Axis]; Q=C+B.Axis[Axis]*B.Half[Axis];
 }
 bool Closest(const FVector3d& P,const FVector3d& Q,const FVector3d& R,const FVector3d& S,FVector3d& Out)
 {
  const FVector3d U=Q-P,V=S-R,W=P-R;
  const double A=Dot(U,U),B=Dot(U,V),C=Dot(V,V),D=Dot(U,W),E=Dot(V,W),Den=A*C-B*B;
  if(!FMath::IsFinite(Den)||A<=0||C<=0) { return false; }
  // Only an exactly zero denominator is parallel.  A fixed absolute threshold
  // is unsound for accepted large extents: a tiny, nonzero cross axis can be
  // the separating axis.  The SAT path below normalizes every nonzero axis.
  double X=Den>0?FMath::Clamp((B*E-C*D)/Den,0.0,1.0):0;
  double Y=(B*X+E)/C;
  if(Y<0) { Y=0; X=FMath::Clamp(-D/A,0.0,1.0); }
  else if(Y>1) { Y=1; X=FMath::Clamp((B-D)/A,0.0,1.0); }
  Out=(P+X*U+R+Y*V)*0.5; return Finite(Out);
 }
 // Reduce a bounded planar contact polygon to a deterministic support polygon.
 // This is not truncation: the four selected points are extrema in two
 // tangent directions, with deterministic deepest-point filling when extrema
 // coincide. Thus an octagon is represented by its support envelope rather
 // than silently accepting the first four clip vertices.
 bool ReduceSupport(FGeometry& G)
 {
  if(G.Count<=MaxPoints) { return true; }
  const FVector3d Ref=FMath::Abs(G.Normal.X)<0.9?FVector3d(1,0,0):FVector3d(0,1,0);
  const FVector3d U=Cross(G.Normal,Ref).GetSafeNormal();
  const FVector3d V=Cross(G.Normal,U).GetSafeNormal();
  if(!Finite(U)||!Finite(V)) { return false; }
  FPoint Source[8]; const int32 SourceCount=G.Count; for(int32 I=0;I<SourceCount;++I) { Source[I]=G.Points[I]; }
  int32 Pick[MaxPoints]={-1,-1,-1,-1}; int32 PickCount=0;
  const FVector3d Dirs[MaxPoints]={U,-U,V,-V};
  for(int32 D=0;D<MaxPoints;++D)
  {
   int32 Best=-1; double BestValue=-TNumericLimits<double>::Max();
   for(int32 I=0;I<SourceCount;++I)
   {
    bool Used=false; for(int32 J=0;J<PickCount;++J) { Used|=Pick[J]==I; }
    if(Used) { continue; }
    const double Value=Dot(Source[I].Position,Dirs[D]);
    if(Value>BestValue||(Value==BestValue&&(Best<0||Source[I].Feature<Source[Best].Feature))) { BestValue=Value; Best=I; }
   }
   if(Best>=0) { Pick[PickCount++]=Best; }
  }
  for(int32 I=0;PickCount<MaxPoints&&I<SourceCount;++I)
  {
   bool Used=false; for(int32 J=0;J<PickCount;++J) { Used|=Pick[J]==I; }
   if(!Used) { Pick[PickCount++]=I; }
  }
  if(PickCount<MaxPoints) { return false; }
  for(int32 I=0;I<MaxPoints;++I) { G.Points[I]=Source[Pick[I]]; }
  G.Count=MaxPoints; return true;
 }
}
bool WorldBox(const FBox& B,const RuneRoomRigidBody::FState& S,FWorldBox& Out,EFailure& F)
{
 if(!Finite(B.Center)||!Finite(B.Half)||!Finite(S.COMWorldM)||!UnitQ(B.Q)||!UnitQ(S.QBodyToWorld)) { return Fail(F,EFailure::NonFinite); }
 FWorldBox C; C.Center=S.COMWorldM+S.QBodyToWorld.RotateVector(B.Center); C.Half=B.Half;
 const FQuat4d Q=S.QBodyToWorld*B.Q;
 C.Axis[0]=Q.RotateVector(FVector3d(1,0,0)); C.Axis[1]=Q.RotateVector(FVector3d(0,1,0)); C.Axis[2]=Q.RotateVector(FVector3d(0,0,1));
 if(!Valid(C)) { return Fail(F,EFailure::InvalidInput); }
 Out=C; F=EFailure::None; return true;
}
bool Intersect(const FWorldBox& A,const FWorldBox& B,FGeometry& Out,FWork& Work,EFailure& F)
{
 if(!Valid(A)||!Valid(B)) { return Fail(F,EFailure::InvalidInput); }
 if(Work.AxisTests<0||Work.AxisTests>100000000||Work.ClipVisits<0||Work.ClipVisits>100000000||Work.Candidates<0||Work.Candidates>100000000) { return Fail(F,EFailure::Capacity); }
 FWork W=Work; FGeometry G; const FVector3d Delta=B.Center-A.Center;
 double Best=TNumericLimits<double>::Max(); int32 Selected=-1; FVector3d N=FVector3d::ZeroVector;
 for(int32 I=0;I<15;++I)
 {
  ++W.AxisTests;
  FVector3d Axis=I<3?A.Axis[I]:I<6?B.Axis[I-3]:Cross(A.Axis[(I-6)/3],B.Axis[(I-6)%3]);
  const double Sq=Axis.SizeSquared();
  if(!FMath::IsFinite(Sq)) { return Fail(F,EFailure::NonFinite); }
  // Cross axes are normalized whenever nonzero; do not discard a small
  // axis using an absolute threshold. Accepted large boxes can make such
  // an axis physically decisive for separation.
  if(Sq==0) { continue; }
  Axis/=FMath::Sqrt(Sq);
  const double Depth=Radius(A,Axis)+Radius(B,Axis)-FMath::Abs(Dot(Delta,Axis));
  if(!FMath::IsFinite(Depth)) { return Fail(F,EFailure::NonFinite); }
  if(Depth<0) { Out=G; Work=W; F=EFailure::None; return true; }
  if(Depth<Best) { Best=Depth; Selected=I; N=Dot(Delta,Axis)<0?-Axis:Axis; }
 }
 if(Selected<0) { return Fail(F,EFailure::Accuracy); }
 G.Normal=N; G.Edge=Selected>=6;
 if(G.Edge)
 {
  FVector3d P,Q,R,S;
  Edge(A,(Selected-6)/3,N,P,Q); Edge(B,(Selected-6)%3,-N,R,S);
  if(!Closest(P,Q,R,S,G.Points[0].Position)) { return Fail(F,EFailure::NonFinite); }
  G.Count=1; G.Points[0].Depth=Best; G.Points[0].Feature=uint32(Selected);
 }
 else
 {
  const bool ReferenceA=Selected<3; const FWorldBox& Ref=ReferenceA?A:B; const FWorldBox& Inc=ReferenceA?B:A;
  const FVector3d RN=ReferenceA?N:-N; const int32 RA=ReferenceA?Selected:Selected-3;
  int32 IA=0;
  for(int32 I=1;I<3;++I) { if(FMath::Abs(Dot(Inc.Axis[I],RN))>FMath::Abs(Dot(Inc.Axis[IA],RN))) { IA=I; } }
  const FVector3d IC=Inc.Center+Inc.Axis[IA]*Inc.Half[IA]*(Dot(Inc.Axis[IA],RN)>0?-1.0:1.0);
  const int32 IU=(IA+1)%3,IV=(IA+2)%3,RU=(RA+1)%3,RV=(RA+2)%3;
  FVector3d Polygon[2][8]; int32 Count=4,Buffer=0;
  const int32 Signs[4][2]={{-1,-1},{1,-1},{1,1},{-1,1}};
  for(int32 I=0;I<4;++I) { Polygon[0][I]=IC+Inc.Axis[IU]*Inc.Half[IU]*Signs[I][0]+Inc.Axis[IV]*Inc.Half[IV]*Signs[I][1]; }
  for(int32 Side=0;Side<4;++Side)
  {
   const int32 Axis=Side<2?RU:RV; const FVector3d SN=Ref.Axis[Axis]*(Side%2?1.0:-1.0); int32 Next=0;
   if(!Clip(Polygon[Buffer],Count,Polygon[1-Buffer],Next,SN,Dot(Ref.Center,SN)+Ref.Half[Axis],W)) { return Fail(F,EFailure::Accuracy); }
   Buffer=1-Buffer; Count=Next;
  }
  const double Face=Dot(Ref.Center,RN)+Ref.Half[RA];
  for(int32 I=0;I<Count;++I)
  {
   const double Depth=Face-Dot(Polygon[Buffer][I],RN);
   if(!FMath::IsFinite(Depth)) { return Fail(F,EFailure::NonFinite); }
   if(Depth<0) { continue; }
   const FVector3d Point=Polygon[Buffer][I]+RN*(Depth*0.5); bool Duplicate=false;
   for(int32 J=0;J<G.Count;++J) { Duplicate|=(G.Points[J].Position-Point).SizeSquared()<=GeometryRoundoff*GeometryRoundoff; }
   if(Duplicate) { continue; }
   ++W.Candidates;
   if(G.Count==MaxPolygonPoints) { return Fail(F,EFailure::Capacity); }
   G.Points[G.Count++]={Point,Depth,uint32(Selected*8+I)};
  }
  if(G.Count==0) { return Fail(F,EFailure::Accuracy); }
  if(!ReduceSupport(G)) { return Fail(F,EFailure::Accuracy); }
 }
 for(int32 I=0;I<G.Count;++I) { if(!Finite(G.Points[I].Position)) { return Fail(F,EFailure::NonFinite); } }
 if(G.Edge) { ++W.Candidates; }
 Out=G; Work=W; F=EFailure::None; return true;
}
bool PlaneContact(const FWorldBox& B,const FPlane& P,FGeometry& Out,FWork& Work,EFailure& F)
{
 if(!Valid(B)||!Finite(P.Inward)||!FMath::IsFinite(P.Offset)||FMath::Abs(P.Inward.SizeSquared()-1)>1.e-8) { return Fail(F,EFailure::InvalidInput); }
 if(Work.ClipVisits<0||Work.ClipVisits>100000000||Work.Candidates<0||Work.Candidates>100000000) { return Fail(F,EFailure::Capacity); }
 FGeometry G; FWork W=Work; G.Normal=-P.Inward;
 for(int32 I=0;I<8;++I)
 {
  ++W.ClipVisits; const FVector3d C=Corner(B,I); const double Depth=P.Offset-Dot(C,P.Inward);
  if(!Finite(C)||!FMath::IsFinite(Depth)) { return Fail(F,EFailure::NonFinite); }
  if(Depth<0) { continue; }
  ++W.Candidates;
  if(G.Count==MaxPolygonPoints) { return Fail(F,EFailure::Capacity); }
  G.Points[G.Count++]={C+P.Inward*(Depth*0.5),Depth,uint32(I)};
 }
 if(!ReduceSupport(G)) { return Fail(F,EFailure::Accuracy); }
 Out=G; Work=W; F=EFailure::None; return true;
}
bool Prepare(const FBodyView* Bodies,int32 Count,FVerifyShape Verify,void* Context,FScratch& S,int32& PairCount,FWork& Work,EFailure& F)
{
 if(Count<0||Count>MaxBodies) { return Fail(F,EFailure::Capacity); }
 if((Count>0&&!Bodies)||!Verify) { return Fail(F,EFailure::InvalidInput); }
 FWork W; W.Bodies=Count; int32 Remaining=MaxQueryUnits,Pairs=0;
 for(int32 I=0;I<Count;++I)
 {
  const FBodyView& B=Bodies[I]; const FShape& Shape=B.Shape;
  if(!(Shape.Owner==B.Key)||Shape.Revision==0||Shape.MaterialToken==0||Shape.Certificate==0) { return Fail(F,EFailure::SourceMismatch); }
  if(Shape.Mode==EShapeMode::CoverRequiresSupport||Shape.BoxCount<1||Shape.BoxCount>MaxBoxes||!FMath::IsFinite(Shape.MinimumCellM)||Shape.MinimumCellM<=0||Shape.COMLocal!=B.Rigid.Mass.COMLocalM) { return Fail(F,EFailure::ShapeNotReady); }
  if(Shape.Mode!=EShapeMode::ExactOccupiedBoxes&&Shape.Mode!=EShapeMode::DeclaredWaterCuboid) { return Fail(F,EFailure::ShapeNotReady); }
  if(Shape.Mode==EShapeMode::DeclaredWaterCuboid&&Shape.BoxCount!=1) { return Fail(F,EFailure::ShapeNotReady); }
  if(!FMath::IsFinite(B.Friction)||B.Friction<0||!FMath::IsFinite(B.Restitution)||B.Restitution<0||B.Restitution>1||!FMath::IsFinite(B.SpecificHeat)||B.SpecificHeat<=0) { return Fail(F,EFailure::InvalidInput); }
  RuneRoomRigidBody::EFailure RF; RuneRoomRigidBody::FEnergy Energy;
  if(!RuneRoomRigidBody::Energy(B.Rigid.Mass,B.Rigid.State,FVector3d::ZeroVector,Energy,RF)) { return Fail(F,EFailure::Conditioning); }
  const int32 Before=Remaining;
  const bool Certified=Verify(Shape,Context,Remaining);
  if(Remaining<0||Remaining>Before) { return Fail(F,EFailure::QueryWorkOverflow); }
  if(!Certified) { return Fail(F,Remaining==0?EFailure::QueryWorkOverflow:EFailure::ShapeNotReady); }
  S.Bodies[I]=B; S.Order[I]=I;
  for(int32 J=0;J<I;++J) { if(B.Key==Bodies[J].Key) { return Fail(F,EFailure::SourceMismatch); } }
  for(int32 J=0;J<Shape.BoxCount;++J)
  {
   FWorldBox Box; if(!WorldBox(Shape.Boxes[J],B.Rigid.State,Box,F)) { return false; }
   ++W.Proxies;
   const FVector3d Ext(Radius(Box,FVector3d(1,0,0)),Radius(Box,FVector3d(0,1,0)),Radius(Box,FVector3d(0,0,1)));
   const FVector3d Lo=Box.Center-Ext,Hi=Box.Center+Ext;
   if(!Finite(Lo)||!Finite(Hi)) { return Fail(F,EFailure::NonFinite); }
   for(int32 K=0;K<3;++K) { S.Min[I][K]=J==0?Lo[K]:FMath::Min(S.Min[I][K],Lo[K]); S.Max[I][K]=J==0?Hi[K]:FMath::Max(S.Max[I][K],Hi[K]); }
  }
 }
 for(int32 I=1;I<Count;++I)
 {
  const int32 Value=S.Order[I]; int32 J=I;
  while(J>0)
  {
   ++W.SortComparisons; const int32 Prev=S.Order[J-1];
   if(S.Min[Prev].X<S.Min[Value].X||(S.Min[Prev].X==S.Min[Value].X&&Bodies[Prev].Key<Bodies[Value].Key)) { break; }
   S.Order[J]=Prev; --J;
  }
  S.Order[J]=Value;
 }
 for(int32 I=0;I<Count;++I)
 {
  const int32 A=S.Order[I];
  for(int32 J=I+1;J<Count;++J)
  {
   const int32 B=S.Order[J]; ++W.PairTests;
   if(S.Min[B].X>S.Max[A].X) { break; }
   if(S.Min[A].Y>S.Max[B].Y||S.Min[B].Y>S.Max[A].Y||S.Min[A].Z>S.Max[B].Z||S.Min[B].Z>S.Max[A].Z) { continue; }
   if(Pairs==MaxPairs) { return Fail(F,EFailure::PairOverflow); }
   S.Pairs[Pairs++]=Bodies[A].Key<Bodies[B].Key?FPair{A,B}:FPair{B,A};
  }
 }
 W.Pairs=Pairs; W.QueryUnits=MaxQueryUnits-Remaining; PairCount=Pairs; Work=W; F=EFailure::None; return true;
}
bool EffectiveMass(const RuneRoomRigidBody::FBody& A,const RuneRoomRigidBody::FBody* B,const FVector3d& Point,const FVector3d& Direction,double& Out,EFailure& F)
{
 if(!Finite(Point)||!Finite(Direction)||FMath::Abs(Direction.SizeSquared()-1)>1.e-8) { return Fail(F,EFailure::InvalidInput); }
 double K=0;
 for(int32 I=0;I<(B?2:1);++I)
 {
  const RuneRoomRigidBody::FBody& Body=I==0?A:*B; RuneRoomRigidBody::EFailure RF;
  RuneRoomRigidBody::FEnergy E; RuneRoomRigidBody::FTensor Tensor; FVector3d Response;
  if(!RuneRoomRigidBody::Energy(Body.Mass,Body.State,FVector3d::ZeroVector,E,RF)||!RuneRoomRigidBody::RotateTensor(Body.Mass.BodyInertia,Body.State.QBodyToWorld,Tensor,RF)) { return Fail(F,EFailure::Conditioning); }
  const FVector3d R=Point-Body.State.COMWorldM;
  if(!RuneRoomRigidBody::SolveSPD(Tensor,Cross(R,Direction),Response,RF)) { return Fail(F,EFailure::Conditioning); }
  K+=1.0/Body.Mass.MassKg+Dot(Direction,Cross(Response,R));
 }
 if(!FMath::IsFinite(K)||K<=0) { return Fail(F,EFailure::Conditioning); }
 Out=K; F=EFailure::None; return true;
}
}

namespace RuneRoomContact
{
namespace
{
 using RuneRoomRigidBody::FSum;
 bool Temporal(const FBodyView& B,double Dt,EFailure& F)
 {
  RuneRoomRigidBody::FTensor T; RuneRoomRigidBody::EFailure RF; double InvSq=0,RadiusM=0;
  if(!RuneRoomRigidBody::RotateTensor(B.Rigid.Mass.BodyInertia,B.Rigid.State.QBodyToWorld,T,RF)) { return Fail(F,EFailure::Conditioning); }
  for(int32 I=0;I<3;++I)
  {
   FVector3d Unit=FVector3d::ZeroVector,Column; Unit[I]=1;
   if(!RuneRoomRigidBody::SolveSPD(T,Unit,Column,RF)) { return Fail(F,EFailure::Conditioning); }
   InvSq+=Column.SizeSquared();
  }
  for(int32 I=0;I<B.Shape.BoxCount;++I) { RadiusM=FMath::Max(RadiusM,B.Shape.Boxes[I].Center.Size()+B.Shape.Boxes[I].Half.Size()); }
  const double Travel=Dt*(B.Rigid.State.VelocityMs.Size()+RadiusM*FMath::Sqrt(InvSq)*B.Rigid.State.AngularMomentumWorld.Size());
  if(!FMath::IsFinite(Travel)) { return Fail(F,EFailure::NonFinite); }
  return Travel<=0.25*B.Shape.MinimumCellM?true:Fail(F,EFailure::TemporalResolution);
 }
 bool AppendGeometry(FGeometry& C,const FGeometry& G,uint32 Feature,EFailure& F)
 {
  if(G.Count==0) { return true; }
  if(C.Count>0&&Dot(C.Normal,G.Normal)<1-1.e-10) { return Fail(F,EFailure::Accuracy); }
  C.Normal=G.Normal;
  for(int32 I=0;I<G.Count;++I)
  {
   bool Duplicate=false;
   for(int32 J=0;J<C.Count;++J) { Duplicate|=(C.Points[J].Position-G.Points[I].Position).SizeSquared()<=GeometryRoundoff*GeometryRoundoff&&FMath::Abs(C.Points[J].Depth-G.Points[I].Depth)<=GeometryRoundoff; }
   if(Duplicate) { continue; }
   if(C.Count==MaxPolygonPoints) { return Fail(F,EFailure::Capacity); }
   C.Points[C.Count]=G.Points[I]; C.Points[C.Count++].Feature+=Feature;
  }
  return true;
 }
 bool Build(FScratch& S,int32 Count,int32 Pairs,const FPlane* Planes,FWork& W,int32& NC,EFailure& F)
 {
  NC=0; ++W.GeometryPasses;
  for(int32 Pair=0;Pair<Pairs;++Pair)
  {
   FConstraint C; C.A=S.Pairs[Pair].A; C.B=S.Pairs[Pair].B;
   FGeometry Raw;
   const FBodyView& A=S.Bodies[C.A]; const FBodyView& B=S.Bodies[C.B];
   for(int32 I=0;I<A.Shape.BoxCount;++I)
   {
    FWorldBox WA; if(!WorldBox(A.Shape.Boxes[I],A.Rigid.State,WA,F)) { return false; }
    for(int32 J=0;J<B.Shape.BoxCount;++J)
    {
     FWorldBox WB; FGeometry G;
     if(!WorldBox(B.Shape.Boxes[J],B.Rigid.State,WB,F)||!Intersect(WA,WB,G,W,F)||!AppendGeometry(Raw,G,uint32((I*MaxBoxes+J)*128),F)) { return false; }
    }
   }
   if(!ReduceSupport(Raw)) { return Fail(F,EFailure::Accuracy); }
   C.Normal=Raw.Normal; C.Count=Raw.Count;
   for(int32 I=0;I<C.Count;++I) { C.Points[I]=Raw.Points[I]; }
   if(C.Count>0) { if(NC==MaxManifolds) { return Fail(F,EFailure::Capacity); } S.Constraints[NC++]=C; }
  }
  for(int32 O=0;O<Count;++O)
  {
   const int32 A=S.Order[O]; const FBodyView& B=S.Bodies[A];
   for(int32 P=0;P<6;++P)
   {
    FConstraint C; C.A=A; C.Plane=P;
    FGeometry Raw;
    for(int32 I=0;I<B.Shape.BoxCount;++I)
    {
     FWorldBox WB; FGeometry G;
     if(!WorldBox(B.Shape.Boxes[I],B.Rigid.State,WB,F)||!PlaneContact(WB,Planes[P],G,W,F)||!AppendGeometry(Raw,G,uint32(I*128),F)) { return false; }
    }
    if(!ReduceSupport(Raw)) { return Fail(F,EFailure::Accuracy); }
    C.Normal=Raw.Normal; C.Count=Raw.Count;
    for(int32 I=0;I<C.Count;++I) { C.Points[I]=Raw.Points[I]; }
    if(C.Count>0) { if(NC==MaxManifolds) { return Fail(F,EFailure::Capacity); } S.Constraints[NC++]=C; }
   }
  }
  return true;
 }
 bool PointVelocity(const FBodyView& B,const FVector3d& Point,FVector3d& V,EFailure& F)
 {
  RuneRoomRigidBody::EFailure RF; FVector3d Omega;
  if(!RuneRoomRigidBody::Omega(B.Rigid.Mass,B.Rigid.State,Omega,RF)) { return Fail(F,EFailure::Conditioning); }
  V=B.Rigid.State.VelocityMs+Cross(Omega,Point-B.Rigid.State.COMWorldM);
  return Finite(V)?true:Fail(F,EFailure::NonFinite);
 }
 bool Relative(const FScratch& S,const FConstraint& C,int32 P,FVector3d& V,EFailure& F)
 {
  FVector3d A,B=FVector3d::ZeroVector;
  if(!PointVelocity(S.Bodies[C.A],C.Points[P].Position,A,F)||(C.B>=0&&!PointVelocity(S.Bodies[C.B],C.Points[P].Position,B,F))) { return false; }
  V=B-A; return Finite(V)?true:Fail(F,EFailure::NonFinite);
 }
 bool Response(const FScratch& S,const FConstraint& C,const FVector3d& Point,const FVector3d& D,FVector3d& Out,EFailure& F)
 {
  Out=FVector3d::ZeroVector;
  for(int32 I=0;I<(C.B>=0?2:1);++I)
  {
   const FBodyView& B=S.Bodies[I==0?C.A:C.B]; const FVector3d R=Point-B.Rigid.State.COMWorldM;
   RuneRoomRigidBody::EFailure RF; FVector3d Angular;
   if(!RuneRoomRigidBody::SolveSPD(S.WorldInertia[I==0?C.A:C.B],Cross(R,D),Angular,RF)) { return Fail(F,EFailure::Conditioning); }
   Out+=D/B.Rigid.Mass.MassKg+Cross(Angular,R);
  }
  return Finite(Out)?true:Fail(F,EFailure::NonFinite);
 }
 bool Impulse(FScratch& S,const FConstraint& C,int32 P,const FVector3d& J,EFailure& F)
 {
  RuneRoomRigidBody::EFailure RF; RuneRoomRigidBody::FState State; double Work;
  FBodyView& A=S.Bodies[C.A];
  if(!RuneRoomRigidBody::ApplyImpulse(A.Rigid.Mass,A.Rigid.State,C.Points[P].Position,-J,State,Work,RF)) { return Fail(F,EFailure::Conditioning); }
  A.Rigid.State=State; ++S.Candidate.Work.ImpulseApplications;
  if(C.B>=0)
  {
   FBodyView& B=S.Bodies[C.B];
   if(!RuneRoomRigidBody::ApplyImpulse(B.Rigid.Mass,B.Rigid.State,C.Points[P].Position,J,State,Work,RF)) { return Fail(F,EFailure::Conditioning); }
   B.Rigid.State=State; ++S.Candidate.Work.ImpulseApplications;
  }
  else
  {
   S.Candidate.ShellImpulse+=J; S.Candidate.ShellAngularImpulse+=Cross(C.Points[P].Position,J);
   if(!Finite(S.Candidate.ShellImpulse)||!Finite(S.Candidate.ShellAngularImpulse)) { return Fail(F,EFailure::NonFinite); }
  }
  return true;
 }
 struct FTally { double K=0,U=0; FVector3d P=FVector3d::ZeroVector,L=FVector3d::ZeroVector; };
 bool Tally(const FBodyView* B,int32 Count,const FVector3d& Gravity,FTally& Out,EFailure& F)
 {
  FSum K,U,P[3],L[3]; RuneRoomRigidBody::EFailure RF;
  for(int32 I=0;I<Count;++I)
  {
   RuneRoomRigidBody::FEnergy E;
   if(!RuneRoomRigidBody::Energy(B[I].Rigid.Mass,B[I].Rigid.State,Gravity,E,RF)||!K.Add(E.TranslationJ)||!K.Add(E.SpinJ)||!U.Add(E.PotentialJ)) { return Fail(F,EFailure::NonFinite); }
   const FVector3d Momentum=B[I].Rigid.State.VelocityMs*B[I].Rigid.Mass.MassKg;
   const FVector3d Angular=B[I].Rigid.State.AngularMomentumWorld+Cross(B[I].Rigid.State.COMWorldM,Momentum);
   for(int32 J=0;J<3;++J) { if(!P[J].Add(Momentum[J])||!L[J].Add(Angular[J])) { return Fail(F,EFailure::NonFinite); } }
  }
  Out.K=K.Total(); Out.U=U.Total(); Out.P=FVector3d(P[0].Total(),P[1].Total(),P[2].Total()); Out.L=FVector3d(L[0].Total(),L[1].Total(),L[2].Total());
  return FMath::IsFinite(Out.K)&&FMath::IsFinite(Out.U)&&Finite(Out.P)&&Finite(Out.L)?true:Fail(F,EFailure::NonFinite);
 }
}
bool Stage(const FBodyView* Bodies,int32 Count,const FPlane* Planes,const FSettings& Settings,FVerifyShape Verify,void* Context,FScratch& S,FResult& Out,EFailure& F)
{
 if(&Out==&S.Candidate||Bodies==S.Bodies||!Planes||!Finite(Settings.Gravity)||!FMath::IsFinite(Settings.Dt)||Settings.Dt<=0||Settings.Dt>1.0/120.0||!FMath::IsFinite(Settings.CorrectionReservationJ)||Settings.CorrectionReservationJ<0) { return Fail(F,EFailure::InvalidInput); }
 for(int32 I=0;I<6;++I)
 {
  if(!Finite(Planes[I].Inward)||!FMath::IsFinite(Planes[I].Offset)||FMath::Abs(Planes[I].Inward.SizeSquared()-1)>1.e-8) { return Fail(F,EFailure::InvalidInput); }
  if(I%2==1)
  {
   if((Planes[I].Inward+Planes[I-1].Inward).Size()>1.e-8||Planes[I].Offset+Planes[I-1].Offset>=0) { return Fail(F,EFailure::InvalidInput); }
   for(int32 J=1;J<I;J+=2) { if(FMath::Abs(Dot(Planes[I].Inward,Planes[J].Inward))>1.e-8) { return Fail(F,EFailure::InvalidInput); } }
  }
 }
 int32 Pairs=0; FWork W;
 if(!Prepare(Bodies,Count,Verify,Context,S,Pairs,W,F)) { return false; }
 for(int32 I=0;I<Count;++I) { if(!Temporal(S.Bodies[I],Settings.Dt,F)) { return false; } }
 int32 NC=0; if(!Build(S,Count,Pairs,Planes,W,NC,F)) { return false; }
 S.Candidate=FResult{}; S.Candidate.Count=Count; S.Candidate.Work=W; S.Candidate.Work.Manifolds=NC;
 FTally Before,After;
 if(!Tally(Bodies,Count,Settings.Gravity,Before,F)) { return false; }
 RuneRoomRigidBody::EFailure RF;
 for(int32 I=0;I<Count;++I)
 {
  S.Displacement[I]=FVector3d::ZeroVector; S.CorrectionTravel[I]=0; S.Contacted[I]=false;
  if(!RuneRoomRigidBody::RotateTensor(S.Bodies[I].Rigid.Mass.BodyInertia,S.Bodies[I].Rigid.State.QBodyToWorld,S.WorldInertia[I],RF)) { return Fail(F,EFailure::Conditioning); }
 }
 for(int32 I=0;I<NC;++I)
 {
  FConstraint& C=S.Constraints[I]; S.Candidate.Work.Contacts+=C.Count;
  S.Contacted[C.A]=true; if(C.B>=0) { S.Contacted[C.B]=true; }
  const double E=C.B<0?S.Bodies[C.A].Restitution:FMath::Min(S.Bodies[C.A].Restitution,S.Bodies[C.B].Restitution);
  for(int32 P=0;P<C.Count;++P)
  {
   FVector3d V; if(!Relative(S,C,P,V,F)) { return false; }
   const double VN=Dot(V,C.Normal); C.Target[P]=VN<-0.2?-E*VN:0;
  }
 }
 for(int32 Iteration=0;Iteration<SolverIterations;++Iteration)
 {
  ++S.Candidate.Work.Iterations;
  for(int32 I=0;I<NC;++I)
  {
   FConstraint& C=S.Constraints[I]; const double Mu=C.B<0?S.Bodies[C.A].Friction:FMath::Min(S.Bodies[C.A].Friction,S.Bodies[C.B].Friction);
   int32 Least=0; for(int32 J=1;J<3;++J) { if(FMath::Abs(C.Normal[J])<FMath::Abs(C.Normal[Least])) { Least=J; } }
   FVector3d Axis=FVector3d::ZeroVector; Axis[Least]=1; const FVector3d U=Cross(C.Normal,Axis).GetSafeNormal(),V=Cross(C.Normal,U);
   for(int32 P=0;P<C.Count;++P)
   {
    FVector3d Rel,RN; if(!Relative(S,C,P,Rel,F)||!Response(S,C,C.Points[P].Position,C.Normal,RN,F)) { return false; }
    const double KN=Dot(C.Normal,RN);
    if(!FMath::IsFinite(KN)||KN<=0) { return Fail(F,EFailure::Conditioning); }
    const double NewN=FMath::Max(0.0,C.NormalImpulse[P]+(C.Target[P]-Dot(Rel,C.Normal))/KN);
    if(!FMath::IsFinite(NewN)) { return Fail(F,EFailure::NonFinite); }
    if(!Impulse(S,C,P,C.Normal*(NewN-C.NormalImpulse[P]),F)) { return false; }
    C.NormalImpulse[P]=NewN;
    FVector3d RU,RV;
    if(!Relative(S,C,P,Rel,F)||!Response(S,C,C.Points[P].Position,U,RU,F)||!Response(S,C,C.Points[P].Position,V,RV,F)) { return false; }
    const double A=Dot(U,RU),B=0.5*(Dot(U,RV)+Dot(V,RU)),D=Dot(V,RV),Det=A*D-B*B;
    if(!FMath::IsFinite(Det)||A<=0||D<=0||Det<=A*D/ RuneRoomRigidBody::MaxCondition) { return Fail(F,EFailure::Conditioning); }
    double TU=C.TangentU[P]+(-D*Dot(Rel,U)+B*Dot(Rel,V))/Det;
    double TV=C.TangentV[P]+(B*Dot(Rel,U)-A*Dot(Rel,V))/Det;
    const double Norm=FMath::Sqrt(TU*TU+TV*TV),Limit=Mu*NewN;
    if(!FMath::IsFinite(Norm)||!FMath::IsFinite(Limit)) { return Fail(F,EFailure::NonFinite); }
    if(Norm>Limit&&Norm>0) { TU*=Limit/Norm; TV*=Limit/Norm; }
    if(!Impulse(S,C,P,U*(TU-C.TangentU[P])+V*(TV-C.TangentV[P]),F)) { return false; }
    C.TangentU[P]=TU; C.TangentV[P]=TV;
   }
  }
 }
 for(int32 I=0;I<NC;++I)
 {
  const FConstraint& C=S.Constraints[I];
  for(int32 P=0;P<C.Count;++P)
  {
   FVector3d Rel; if(!Relative(S,C,P,Rel,F)) { return false; }
   const double VN=Dot(Rel,C.Normal);
   const double Mu=C.B<0?S.Bodies[C.A].Friction:FMath::Min(S.Bodies[C.A].Friction,S.Bodies[C.B].Friction);
   const double Disk=FMath::Sqrt(C.TangentU[P]*C.TangentU[P]+C.TangentV[P]*C.TangentV[P])-Mu*C.NormalImpulse[P];
   S.Candidate.Work.MaxFrictionDiskResidual=FMath::Max(S.Candidate.Work.MaxFrictionDiskResidual,Disk);
   if(!FMath::IsFinite(VN)||!FMath::IsFinite(Disk)||Disk>1.e-12||VN<C.Target[P]-1.e-8||(C.NormalImpulse[P]>1.e-8&&FMath::Abs(VN-C.Target[P])>1.e-8)) { return Fail(F,EFailure::Accuracy); }
  }
 }
 if(!Tally(S.Bodies,Count,Settings.Gravity,After,F)) { return false; }
 FSum DeltaK,AffectedK;
 for(int32 I=0;I<Count;++I)
 {
  const auto& A=Bodies[I].Rigid; const auto& B=S.Bodies[I].Rigid; FVector3d WA,WB;
  if(!RuneRoomRigidBody::Omega(A.Mass,A.State,WA,RF)||!RuneRoomRigidBody::Omega(B.Mass,B.State,WB,RF)) { return Fail(F,EFailure::Conditioning); }
  const double Translation=0.5*A.Mass.MassKg*Dot(B.State.VelocityMs-A.State.VelocityMs,B.State.VelocityMs+A.State.VelocityMs);
  const double Spin=0.5*Dot(B.State.AngularMomentumWorld-A.State.AngularMomentumWorld,WB+WA);
  if(!DeltaK.Add(Translation)||!DeltaK.Add(Spin)||!AffectedK.Add(FMath::Abs(Translation))||!AffectedK.Add(FMath::Abs(Spin))) { return Fail(F,EFailure::NonFinite); }
 }
 FWork& Audit=S.Candidate.Work; Audit.ImpulseEnergyDeltaJ=DeltaK.Total();
 const double EnergyGate=0.01+1.e-8*FMath::Max(1.0,AffectedK.Total());
 if(Audit.ImpulseEnergyDeltaJ>EnergyGate) { return Fail(F,EFailure::PassiveEnergyCreation); }
 Audit.DissipationJ=FMath::Max(0.0,-Audit.ImpulseEnergyDeltaJ);
 FSum Capacity;
 int32 LastContact=-1;
 for(int32 O=0;O<Count;++O) { const int32 I=S.Order[O]; if(S.Contacted[I]) { LastContact=I; if(!Capacity.Add(Bodies[I].Rigid.Mass.MassKg*Bodies[I].SpecificHeat)) { return Fail(F,EFailure::NonFinite); } } }
 if(!FMath::IsFinite(Capacity.Total())||(Audit.DissipationJ>0&&Capacity.Total()<=0)) { return Fail(F,EFailure::NonFinite); }
 double RemainingHeat=Audit.DissipationJ;
 for(int32 O=0;O<Count;++O)
 {
  const int32 I=S.Order[O]; if(!S.Contacted[I]) { continue; }
  const double Heat=I==LastContact?RemainingHeat:Audit.DissipationJ*(Bodies[I].Rigid.Mass.MassKg*Bodies[I].SpecificHeat/Capacity.Total());
  if(!FMath::IsFinite(Heat)||Heat<0) { return Fail(F,EFailure::NonFinite); }
  S.Candidate.HeatJ[I]=Heat; RemainingHeat-=Heat;
 }
 for(int32 I=0;I<Count;++I) { if(!Temporal(S.Bodies[I],Settings.Dt,F)) { return false; } }
 if(Settings.CorrectPositions)
 {
  for(int32 Iteration=0;Iteration<SolverIterations;++Iteration)
  {
   ++Audit.CorrectionPasses; bool Moved=false;
   if(!Build(S,Count,Pairs,Planes,Audit,NC,F)) { return false; }
   for(int32 I=0;I<NC;++I)
   {
    const FConstraint& C=S.Constraints[I]; double Depth=0;
    for(int32 P=0;P<C.Count;++P) { Depth=FMath::Max(Depth,C.Points[P].Depth); }
    if(Depth<=GeometryRoundoff) { continue; }
    const double IA=1/S.Bodies[C.A].Rigid.Mass.MassKg,IB=C.B<0?0:1/S.Bodies[C.B].Rigid.Mass.MassKg;
    const FVector3d DA=-C.Normal*((Depth+GeometryRoundoff)*IA/(IA+IB));
    const FVector3d DB=C.Normal*((Depth+GeometryRoundoff)*IB/(IA+IB));
    S.Bodies[C.A].Rigid.State.COMWorldM+=DA; S.Displacement[C.A]+=DA; S.CorrectionTravel[C.A]+=DA.Size();
    if(C.B>=0) { S.Bodies[C.B].Rigid.State.COMWorldM+=DB; S.Displacement[C.B]+=DB; S.CorrectionTravel[C.B]+=DB.Size(); }
    Moved=true;
   }
   for(int32 I=0;I<Count;++I)
   {
    const double Displacement=S.CorrectionTravel[I]; Audit.MaxDisplacementM=FMath::Max(Audit.MaxDisplacementM,Displacement);
    if(!FMath::IsFinite(Displacement)||Displacement>FMath::Min(0.001,0.1*S.Bodies[I].Shape.MinimumCellM)) { return Fail(F,EFailure::Accuracy); }
   }
   if(!Moved) { break; }
  }
 }
 if(!Build(S,Count,Pairs,Planes,Audit,NC,F)) { return false; }
 for(int32 I=0;I<NC;++I) { for(int32 P=0;P<S.Constraints[I].Count;++P) { if(S.Constraints[I].Points[P].Depth>GeometryRoundoff) { return Fail(F,Settings.CorrectPositions?EFailure::Accuracy:EFailure::UnfundedCorrection); } } }
 for(int32 A=0;A<Count;++A)
 {
  for(int32 B=A+1;B<Count;++B)
  {
   ++Audit.AuditPairTests;
   bool Known=false; for(int32 P=0;P<Pairs;++P) { ++Audit.MembershipTests; Known|=(S.Pairs[P].A==A&&S.Pairs[P].B==B)||(S.Pairs[P].A==B&&S.Pairs[P].B==A); }
   if(Known) { continue; }
   for(int32 I=0;I<S.Bodies[A].Shape.BoxCount;++I)
   {
    FWorldBox WA; if(!WorldBox(S.Bodies[A].Shape.Boxes[I],S.Bodies[A].Rigid.State,WA,F)) { return false; }
    for(int32 J=0;J<S.Bodies[B].Shape.BoxCount;++J)
    {
     FWorldBox WB; FGeometry G;
     if(!WorldBox(S.Bodies[B].Shape.Boxes[J],S.Bodies[B].Rigid.State,WB,F)||!Intersect(WA,WB,G,Audit,F)) { return false; }
     for(int32 P=0;P<G.Count;++P) { if(G.Points[P].Depth>GeometryRoundoff) { return Fail(F,EFailure::Accuracy); } }
    }
   }
  }
 }
 FTally Final; if(!Tally(S.Bodies,Count,Settings.Gravity,Final,F)) { return false; }
 FSum CorrectionSum;
 for(int32 I=0;I<Count;++I) { if(!CorrectionSum.Add(-S.Bodies[I].Rigid.Mass.MassKg*Dot(Settings.Gravity,S.Displacement[I]))) { return Fail(F,EFailure::NonFinite); } }
 const double Correction=CorrectionSum.Total();
 if(!FMath::IsFinite(Correction)) { return Fail(F,EFailure::NonFinite); }
 Audit.CorrectionWorkJ=FMath::Max(0.0,Correction); Audit.CorrectionLossJ=FMath::Max(0.0,-Correction);
 if(Audit.CorrectionWorkJ>Settings.CorrectionReservationJ) { return Fail(F,EFailure::UnfundedCorrection); }
 FSum DP[3],DL[3],Heat,ActivityP,ActivityL;
 for(int32 I=0;I<Count;++I)
 {
  const auto& A=Bodies[I].Rigid; const auto& B=S.Bodies[I].Rigid;
  const FVector3d PB=B.State.VelocityMs*B.Mass.MassKg;
  const FVector3d Momentum=(B.State.VelocityMs-A.State.VelocityMs)*A.Mass.MassKg;
  const FVector3d Angular=B.State.AngularMomentumWorld-A.State.AngularMomentumWorld+Cross(A.State.COMWorldM,Momentum)+Cross(S.Displacement[I],PB);
  for(int32 J=0;J<3;++J) { if(!DP[J].Add(Momentum[J])||!DL[J].Add(Angular[J])) { return Fail(F,EFailure::NonFinite); } }
  if(!Heat.Add(S.Candidate.HeatJ[I])||!ActivityP.Add(Momentum.Size())||!ActivityL.Add(Angular.Size())) { return Fail(F,EFailure::NonFinite); }
 }
 for(int32 J=0;J<3;++J) { if(!DP[J].Add(S.Candidate.ShellImpulse[J])||!DL[J].Add(S.Candidate.ShellAngularImpulse[J])) { return Fail(F,EFailure::NonFinite); } }
 Audit.MomentumResidual=FVector3d(DP[0].Total(),DP[1].Total(),DP[2].Total()).Size();
 Audit.AngularResidual=FVector3d(DL[0].Total(),DL[1].Total(),DL[2].Total()).Size();
 Audit.EnergyResidualJ=Audit.ImpulseEnergyDeltaJ+Heat.Total();
 if(!FMath::IsFinite(Audit.MomentumResidual)||!FMath::IsFinite(Audit.AngularResidual)||Audit.MomentumResidual>1.e-8+1.e-6*ActivityP.Total()||Audit.AngularResidual>1.e-8+1.e-6*ActivityL.Total()||FMath::Abs(Audit.EnergyResidualJ)>EnergyGate) { return Fail(F,EFailure::Conservation); }
 int32 Remaining=MaxQueryUnits-Audit.QueryUnits;
 for(int32 I=0;I<Count;++I)
 {
  const int32 Previous=Remaining; const bool ValidShape=Verify(Bodies[I].Shape,Context,Remaining);
  if(Remaining<0||Remaining>Previous) { return Fail(F,EFailure::QueryWorkOverflow); }
  if(!ValidShape) { return Fail(F,EFailure::SourceMismatch); }
  if(!Temporal(S.Bodies[I],Settings.Dt,F)) { return false; }
  S.Candidate.States[I]=S.Bodies[I].Rigid.State;
 }
 Audit.QueryUnits=MaxQueryUnits-Remaining;
 Out=S.Candidate; F=EFailure::None; return true;
}
}
