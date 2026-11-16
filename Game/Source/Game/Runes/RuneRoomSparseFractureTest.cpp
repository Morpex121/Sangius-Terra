#include "RuneRoomSparseFracture.h"
#include "RuneRoomSourcePreparation.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneFractureUncertifiedR1,
    "Game.Runes.Physics.FullRoom.FractureUncertifiedR1", EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneFractureUncertifiedR1::RunTest(const FString&)
{
    auto B=MakeShared<RuneRoomSparseVoxel::FBudget>();
    RuneRoomSparseVoxel::FSource S;
    TestTrue(TEXT("empty root construction"),RuneRoomSparseVoxel::FSnapshot::Create(B,FIntVector(1,1,1),71,S)==RuneRoomSparseVoxel::EResult::Ok);
    auto Sentinel=RuneRoomSourcePreparation::FPreparedSource::UncertifiedSentinelForTest();
    RuneRoomSourceMaterial::FRegistry Mapping;
    TestFalse(TEXT("sentinel never authorizes production"),Sentinel->ValidateFracture(S,Mapping,FVector::ZeroVector,FVector::OneVector));
    auto Q=MakeShared<RuneRoomSparseFracture::FQueue>(B);
    RuneRoomSparseFracture::FJob J(Q);
    RuneRoomSparseFracture::FInput In; In.Snapshot=S; In.RootCertificate=Sentinel;
    TestFalse(TEXT("caller false protection flags cannot authorize"),J.Begin(In));
    TestTrue(TEXT("provenance rejection"),J.Failure()==RuneRoomSparseFracture::EFailure::Replay);
    TestEqual(TEXT("rejection no queue admission"),Q->Jobs(),0);
    TestFalse(TEXT("no published output"),J.Output().IsValid());
    return true;
}

namespace
{
using namespace RuneRoomSparseFracture;
FSource Fixture(const TSharedRef<FBudget>& B, int32 Shape)
{
    FInitialBuilder Builder; FSource Out;
    if (Builder.Begin(B, FIntVector(5,5,5), 71) != EResult::Ok) { return Out; }
    for (int32 I = 0; I < 125; ++I)
    {
        FIntVector C(I%5,(I/5)%5,I/25);
        FCell V;
        // Nested cavity, concave notch, isolated island, or asymmetric connected solid.
        V.bOccupied = Shape == 0 ? !(C.X == 2 && C.Y == 2 && C.Z == 2)
            : Shape == 1 ? !(C.X > 1 && C.Y > 1 && C.Z > 1)
            : Shape == 2 ? (C == FIntVector(0,0,0) || C == FIntVector(4,4,4))
            : Shape == 3 ? (C.X < 4 && !(C.Y == 3 && C.Z > 2))
            : (C.Y == 0 && C.Z == 0 && C.X < (Shape == 4 ? 2 : 3));
        if(Shape==4 && V.bOccupied) V.InteriorFaces=uint8(1<<(C.X==0 ? 1 : 0));
        V.Material = uint8(C.Z % 2);
        bool Accepted = false; int32 Used;
        while (!Accepted) if (Builder.PumpCell(C,V,4096,Used,Accepted) != EResult::Ok) { return Out; }
    }
    Builder.Commit(Out); return Out;
}
FInput Request(const FSource& S, EMaterialType Material)
{
    FInput I; I.bUncertifiedFixtureForTest = true; I.Snapshot = S; I.Max = FIntVector(4,4,4); I.Seed = 113;
    I.CellSizeM = FVector(0.02,0.03,0.04); I.RequestOrdinal = 1;
    FString Error; I.Materials.Begin(TEXT("Synthetic/F2a"),Material,Error);
    I.Materials.DeclareSection(0,Error); I.Materials.DeclareSection(1,Error);
    I.WorkLimit = JobWork; return I;
}
FOutput Run(const TSharedRef<FQueue>& Q, const FInput& I, int32 Step, FAutomationTestBase& T)
{
    FJob J(Q); if (!J.Begin(I)) { T.AddError(TEXT("synthetic Begin rejected")); return {}; }
    int32 Used;
    while (J.Status() == EStatus::Running || J.Status() == EStatus::Cleaning)
    {
        J.Pump(Step,Used);
        if (Used < 0 || Used > FMath::Min(Step,4096)) { T.AddError(TEXT("elementary step cap")); break; }
    }
    if(J.Status()==EStatus::Cleaning) { T.AddError(TEXT("Run drain incomplete; no retirement release")); return {}; }
    if(Q->Retirements()) Q->ReleaseRetiredSources();
    T.TestTrue(TEXT("atomic ready"),J.Status() == EStatus::Ready);
    return J.Output();
}
void Oracle(const FInput& In, const FOutput& O, FAutomationTestBase& T)
{
    const FSource& S=In.Snapshot;
    if (!O) { T.AddError(TEXT("missing output")); return; }
    if (!S || S->Dimensions()!=FIntVector(5,5,5) || O->FragmentCount<0 || O->FragmentCount>MaxFragments || O->RemovedCount<0 || O->RemovedCount>MaxEdits)
    { T.AddError(TEXT("bounded oracle input/counts")); return; }
    const double Volume=In.CellSizeM.X*In.CellSizeM.Y*In.CellSizeM.Z;
    int32 Seen[125]={}, Owner[125], Material[256]={}, Removed[256]={}, OriginalCounts[256]={};
    uint8 Faces[125]={}; bool Debited[125]={};
    double RemovedVolume[256]={}, RemovedMass[256]={}, SurvivingMass=0, OriginalMass=0;
    int32 Surviving=0, OriginalCount=0;
    for(int32 I=0; I<125; ++I)
    {
        Owner[I]=INDEX_NONE; FIntVector C; FCell V; S->Coordinates(I,C); S->Read(C,V);
        if(!V.bOccupied) continue;
        RuneRoomSourceMaterial::FDeclaration D;
        if(!In.Materials.Resolve(V.Material,D)) { T.AddError(TEXT("oracle original material unresolved")); return; }
        ++OriginalCount; ++OriginalCounts[V.Material]; OriginalMass+=Volume*D.Profile.Density;
    }
    for (int32 K=0; K<O->FragmentCount; ++K)
    {
        const auto& F=O->Fragments[K]; int32 Cells=0, Anchor=INDEX_NONE; double Mass=0;
        if(!F.Snapshot || F.Snapshot->Dimensions()!=S->Dimensions()) { T.AddError(TEXT("fragment snapshot dimensions")); return; }
        for(int32 I=0; I<125; ++I)
        {
            FIntVector C; FCell V,Original; S->Coordinates(I,C); F.Snapshot->Read(C,V); S->Read(C,Original);
            if(!V.bOccupied) continue;
            if(Anchor==INDEX_NONE) Anchor=I;
            ++Seen[I]; ++Cells; ++Material[V.Material]; Owner[I]=K; Faces[I]=V.InteriorFaces;
            T.TestTrue(TEXT("no cavity/exterior fill"),Original.bOccupied);
            T.TestEqual(TEXT("material invariant"),V.Material,Original.Material);
            T.TestTrue(TEXT("inherited face preservation"),(V.InteriorFaces&Original.InteriorFaces)==Original.InteriorFaces);
            T.TestEqual(TEXT("six face bits only"),uint8(V.InteriorFaces&0xc0),uint8(0));
            FCellId Id,OriginalId; F.Snapshot->Identity(C,Id); S->Identity(C,OriginalId);
            T.TestEqual(TEXT("root identity"),Id.Source,OriginalId.Source);
            T.TestEqual(TEXT("lattice index"),Id.Index,I);
            RuneRoomSourceMaterial::FDeclaration D;
            if(!In.Materials.Resolve(V.Material,D)) { T.AddError(TEXT("oracle survivor material unresolved")); return; }
            Mass+=Volume*D.Profile.Density;
        }
        T.TestEqual(TEXT("component membership count"),Cells,F.Cells);
        T.TestTrue(TEXT("component volume"),FMath::IsNearlyEqual(F.VolumeM3,Cells*Volume,1.e-12));
        T.TestTrue(TEXT("component mass"),FMath::IsNearlyEqual(F.MassKg,Mass,1.e-12));
        Surviving+=Cells; SurvivingMass+=Mass;
        T.TestEqual(TEXT("minimum occupied anchor"),F.Id.Anchor,Anchor);
        if(Anchor==INDEX_NONE || F.Id.Anchor<0 || F.Id.Anchor>=125) { T.AddError(TEXT("bounded occupied component anchor")); return; }
        FIntVector AC; S->Coordinates(Anchor,AC); FCellId Root; S->Identity(AC,Root);
        T.TestEqual(TEXT("full ID root"),F.Id.Root,Root.Source);
        T.TestEqual(TEXT("full ID seed"),F.Id.Seed,In.Seed);
        T.TestEqual(TEXT("full ID ordinal"),F.Id.Ordinal,In.RequestOrdinal);
        T.TestEqual(TEXT("full ID version"),F.Id.Version,AlgorithmVersion);
        T.TestTrue(TEXT("synthetic ID namespace"),!In.Ticket && F.Id.RoomNamespace==FGuid());
        T.TestTrue(TEXT("anchor local offset"),F.LocalFrameOffsetM.Equals(In.OriginM+FVector(AC)*In.CellSizeM,1.e-12));
        for(int32 L=0; L<K; ++L)
        {
            const auto& Other=O->Fragments[L].Id;
            T.TestFalse(TEXT("unique full fragment tuple"),F.Id.Root==Other.Root && F.Id.Seed==Other.Seed && F.Id.Ordinal==Other.Ordinal && F.Id.Version==Other.Version && F.Id.Anchor==Other.Anchor && F.Id.RoomNamespace==Other.RoomNamespace);
        }
        bool Reached[125]={}; int32 Queue[125],H=0,N=0;
        Queue[N++]=Anchor; Reached[Anchor]=true;
        while(H<N)
        {
            FIntVector C; F.Snapshot->Coordinates(Queue[H++],C); FCell V; F.Snapshot->Read(C,V);
            for(int32 Face=0; Face<6; ++Face)
            {
                FIntVector Next; int32 Index; FCell W;
                if(!F.Snapshot->Neighbor(C,EFace(Face),Next)) continue;
                F.Snapshot->Index(Next,Index); F.Snapshot->Read(Next,W);
                if(W.bOccupied && !Reached[Index] && !(V.InteriorFaces&(1<<Face)) && !(W.InteriorFaces&(1<<(Face^1))))
                { Reached[Index]=true; Queue[N++]=Index; }
            }
        }
        T.TestEqual(TEXT("independent connectivity"),N,Cells);
    }
    for(int32 K=0; K<O->RemovedCount; ++K)
    {
        const auto& R=O->Removed[K];
        if(R.Index<0 || R.Index>=125) { T.AddError(TEXT("bounded removed root index")); return; }
        FIntVector C; FCell V; FCellId Id; S->Coordinates(R.Index,C); S->Read(C,V); S->Identity(C,Id);
        T.TestTrue(TEXT("removed originally occupied"),V.bOccupied);
        T.TestEqual(TEXT("removed material identity"),R.Material,V.Material);
        T.TestEqual(TEXT("removed root"),R.Root,Id.Source);
        T.TestEqual(TEXT("removed lattice identity"),R.Index,Id.Index);
        ++Seen[R.Index]; ++Removed[R.Material]; Debited[R.Index]=true;
        T.TestTrue(TEXT("debit volume"),FMath::IsNearlyEqual(R.VolumeM3,Volume,1.e-12));
        RuneRoomSourceMaterial::FDeclaration D;
        if(!In.Materials.Resolve(R.Material,D)) { T.AddError(TEXT("oracle debit material unresolved")); return; }
        RemovedVolume[R.Material]+=Volume; RemovedMass[R.Material]+=Volume*D.Profile.Density;
    }
    for(int32 I=0; I<125; ++I)
    {
        FIntVector C; FCell V; S->Coordinates(I,C); S->Read(C,V);
        T.TestEqual(TEXT("exact occupied multiset"),Seen[I],V.bOccupied ? 1 : 0);
        if(Owner[I]==INDEX_NONE) continue;
        for(int32 Face=0; Face<6; ++Face)
        {
            FIntVector Next; int32 J;
            if(!S->Neighbor(C,EFace(Face),Next)) { T.TestEqual(TEXT("exterior face unchanged"),uint8(Faces[I]&(1<<Face)),uint8(V.InteriorFaces&(1<<Face))); continue; }
            S->Index(Next,J); FCell W; S->Read(Next,W);
            if(Debited[J]) T.TestTrue(TEXT("removed neighbor exposed face"),(Faces[I]&(1<<Face))!=0);
            else if(Owner[J]!=INDEX_NONE)
            {
                const bool Blocked=(Faces[I]&(1<<Face))!=0, Opposite=(Faces[J]&(1<<(Face^1)))!=0;
                T.TestEqual(TEXT("opposite six-face symmetry"),Blocked,Opposite);
                if(!Blocked && !Opposite) T.TestEqual(TEXT("maximal unblocked component partition"),Owner[I],Owner[J]);
                if(Owner[I]!=Owner[J]) T.TestTrue(TEXT("distinct components have separating face"),Blocked && Opposite);
            }
            else if(!W.bOccupied) T.TestEqual(TEXT("original cavity face unchanged"),uint8(Faces[I]&(1<<Face)),uint8(V.InteriorFaces&(1<<Face)));
        }
    }
    double TotalRemovedMass=0,TotalRemovedVolume=0;
    for(int32 M=0; M<256; ++M)
    {
        T.TestEqual(TEXT("material surviving summary"),Material[M],O->Materials[M].Surviving);
        T.TestEqual(TEXT("material removed summary"),Removed[M],O->Materials[M].Removed);
        T.TestEqual(TEXT("material occupancy conservation"),Material[M]+Removed[M],OriginalCounts[M]);
        T.TestTrue(TEXT("material removed volume"),FMath::IsNearlyEqual(O->Materials[M].RemovedVolumeM3,RemovedVolume[M],1.e-12));
        T.TestTrue(TEXT("material removed mass"),FMath::IsNearlyEqual(O->Materials[M].RemovedMassKg,RemovedMass[M],1.e-12));
        TotalRemovedMass+=RemovedMass[M]; TotalRemovedVolume+=RemovedVolume[M];
    }
    T.TestEqual(TEXT("surviving total summary"),O->SurvivingCount,Surviving);
    T.TestEqual(TEXT("root occupancy conserved"),Surviving+O->RemovedCount,OriginalCount);
    T.TestTrue(TEXT("root volume conserved"),FMath::IsNearlyEqual(Surviving*Volume+TotalRemovedVolume,OriginalCount*Volume,1.e-12));
    T.TestTrue(TEXT("root mass conserved"),FMath::IsNearlyEqual(SurvivingMass+TotalRemovedMass,OriginalMass,1.e-12));
    T.TestEqual(TEXT("requested energy binding"),O->RequestedEnergyJ,In.ProposedEnergyJ);
    T.TestTrue(TEXT("finite nonnegative residual energy"),FMath::IsFinite(O->FractureWorkJ) && FMath::IsFinite(O->UnallocatedEnergyJ) && O->FractureWorkJ>=0 && O->UnallocatedEnergyJ>=0);
    T.TestTrue(TEXT("energy residual conservation"),FMath::IsNearlyEqual(O->FractureWorkJ+O->UnallocatedEnergyJ,O->RequestedEnergyJ,1.e-12));
    T.TestTrue(TEXT("energy explicit, not financed"),O->FractureWorkJ<=O->RequestedEnergyJ && O->bRequiresF3ResidualAccounting);
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRunePreservedBondTest,"Game.Runes.Physics.FullRoom.PreservedBondPartition",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRunePreservedBondTest::RunTest(const FString&)
{
 auto B=MakeShared<FBudget>(); auto Q=MakeShared<FQueue>(B);
 auto S=Fixture(B,0); auto I=Request(S,EMaterialType::Stone);
 I.bPreserveCells=true; I.ProposedEnergyJ=1000;
 auto O=Run(Q,I,4096,*this); Oracle(I,O,*this);
 if(!O) { AddError(TEXT("preserved bond fixture must complete")); return false; }
 TestEqual(TEXT("no deleted material even at removal energy"),O->RemovedCount,0);
 int32 Occupied=0;
 for(int32 N=0;N<125;++N) { FIntVector C; FCell V; S->Coordinates(N,C); S->Read(C,V); Occupied+=V.bOccupied?1:0; }
 TestEqual(TEXT("all parent occupancy survives"),O->SurvivingCount,Occupied);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSparseFractureTest,"RuneRoom.F2a.SparseFracture",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneSparseFractureTest::RunTest(const FString&)
{
    auto B=MakeShared<FBudget>(); auto Q=MakeShared<FQueue>(B);
    for (EMaterialType M : {EMaterialType::Wood,EMaterialType::Metal,EMaterialType::Stone})
    for (int32 Shape=0; Shape<4; ++Shape)
    {
        auto S=Fixture(B,Shape); TestTrue(TEXT("fixture source"),S.IsValid()); if (!S) { return false; }
        auto I=Request(S,M); RuneRoomSourceMaterial::FDeclaration D; I.Materials.Resolve(0,D);
        I.ProposedEnergyJ=Shape==2 ? 0 : D.Profile.FractureJ*0.000024*125*0.9;
        auto A=Run(Q,I,1,*this), C=Run(Q,I,17,*this), E=Run(Q,I,4096,*this);
        Oracle(I,A,*this); Oracle(I,C,*this); Oracle(I,E,*this);
        if (!A || !C || !E) { continue; }
        TestEqual(TEXT("deterministic work"),A->ElementaryWork,E->ElementaryWork);
        TestEqual(TEXT("deterministic count"),A->FragmentCount,C->FragmentCount);
        TestEqual(TEXT("deterministic debit"),A->RemovedCount,E->RemovedCount);
        for (int32 K=0; K<A->FragmentCount; ++K)
        {
            TestEqual(TEXT("stable full root"),A->Fragments[K].Id.Root,E->Fragments[K].Id.Root);
            TestEqual(TEXT("stable full seed"),A->Fragments[K].Id.Seed,E->Fragments[K].Id.Seed);
            TestEqual(TEXT("stable full ordinal"),A->Fragments[K].Id.Ordinal,E->Fragments[K].Id.Ordinal);
            TestEqual(TEXT("stable full version"),A->Fragments[K].Id.Version,E->Fragments[K].Id.Version);
            TestTrue(TEXT("stable room namespace"),A->Fragments[K].Id.RoomNamespace==E->Fragments[K].Id.RoomNamespace);
            TestEqual(TEXT("stable component anchor"),A->Fragments[K].Id.Anchor,E->Fragments[K].Id.Anchor);
            for (int32 Cell=0; Cell<125; ++Cell)
            {
                FIntVector Coord; S->Coordinates(Cell,Coord); FCell V,W;
                A->Fragments[K].Snapshot->Read(Coord,V); E->Fragments[K].Snapshot->Read(Coord,W);
                TestTrue(TEXT("deterministic membership/faces"),V.bOccupied==W.bOccupied && V.InteriorFaces==W.InteriorFaces);
            }
        }
        if (A->FragmentCount)
        {
            auto Child=I; Child.Snapshot=A->Fragments[0].Snapshot; Child.ProposedEnergyJ=0; ++Child.RequestOrdinal;
            auto Desc=Run(Q,Child,17,*this); Oracle(Child,Desc,*this);
        }
        if(Shape==3)
        {
            auto Different=I; Different.Seed=114;
            auto Changed=Run(Q,Different,17,*this); bool GeometryChanged=false;
            if(Changed)
            {
                Oracle(Different,Changed,*this);
                TestTrue(TEXT("seed pair nontrivial work"),A->FractureWorkJ>0 && Changed->FractureWorkJ>0);
                TestTrue(TEXT("seed pair retains occupied geometry"),A->SurvivingCount>1 && Changed->SurvivingCount>1);
                TestTrue(TEXT("seed pair partition nontrivial"),A->FragmentCount>1 && Changed->FragmentCount>1);
                // Canonical partition labels are minimum occupied root-cell anchors, not seed/ID hashes.
                for(int32 Cell=0; Cell<125; ++Cell)
                {
                    FIntVector PartitionCell; S->Coordinates(Cell,PartitionCell); int32 LabelA=INDEX_NONE,LabelB=INDEX_NONE; uint8 FacesA=0,FacesB=0;
                    for(int32 K=0; K<A->FragmentCount; ++K) { FCell V; A->Fragments[K].Snapshot->Read(PartitionCell,V); if(V.bOccupied) { LabelA=A->Fragments[K].Id.Anchor; FacesA=V.InteriorFaces; } }
                    for(int32 K=0; K<Changed->FragmentCount; ++K) { FCell V; Changed->Fragments[K].Snapshot->Read(PartitionCell,V); if(V.bOccupied) { LabelB=Changed->Fragments[K].Id.Anchor; FacesB=V.InteriorFaces; } }
                    GeometryChanged|=LabelA!=LabelB || FacesA!=FacesB;
                }
            }
            TestTrue(TEXT("113 vs114 nontrivial-energy canonical geometry differs"),GeometryChanged);
        }
        const uint64 Retained=B->Used(EPool::Voxel);
        auto CheckReject=[&](FInput Bad,RuneRoomSparseFracture::EFailure Why)
        {
            FJob J(Q); if(J.Begin(Bad)) { int32 U; while(J.Status()==EStatus::Running || J.Status()==EStatus::Cleaning) J.Pump(4096,U); }
            TestTrue(TEXT("rejected transaction unpublished"),!J.Output()); TestTrue(TEXT("failure reason"),J.Failure()==Why);
            Q->ReleaseRetiredSources();
            TestEqual(TEXT("prior output reservation rollback after owner retirement"),B->Used(EPool::Voxel),Retained);
        };
        auto Bad=I; Bad.bWater=true; CheckReject(Bad,RuneRoomSparseFracture::EFailure::Protected);
        Bad=I; Bad.bProtectedShell=true; CheckReject(Bad,RuneRoomSparseFracture::EFailure::Protected);
        Bad=I; Bad.WorkLimit=17; CheckReject(Bad,RuneRoomSparseFracture::EFailure::WorkCap);
        if(Shape==2) { Bad=I; Bad.FragmentCap=1; CheckReject(Bad,RuneRoomSparseFracture::EFailure::FragmentCap); }
        { FJob J(Q); TestTrue(TEXT("cancel admission"),J.Begin(I)); int32 U; J.Pump(17,U); J.Cancel(); while(J.Status()==EStatus::Cleaning) J.Pump(1,U); TestTrue(TEXT("cancel no publication"),!J.Output()); }
        Q->ReleaseRetiredSources();
        TestEqual(TEXT("cancel releases scratch after owner retirement"),B->Used(EPool::Voxel),Retained);
        B->FailReservationAfter(0); CheckReject(I,RuneRoomSparseFracture::EFailure::Budget); B->FailReservationAfter(INDEX_NONE);
        B->FailReservationAfter(1); CheckReject(I,RuneRoomSparseFracture::EFailure::Budget); B->FailReservationAfter(INDEX_NONE);
        B->FailReservationAfter(4); CheckReject(I,RuneRoomSparseFracture::EFailure::Budget); B->FailReservationAfter(INDEX_NONE);
        I.ProposedEnergyJ=D.Profile.FractureJ*0.000024*125*64;
        auto Removal=Run(Q,I,4096,*this); Oracle(I,Removal,*this);
        TestTrue(TEXT("explicit high-energy removal debit"),Removal && Removal->RemovedCount>0);
        { FJob J(Q),K(Q),L(Q); TestTrue(TEXT("two jobs admitted"),J.Begin(I)&&K.Begin(I)); TestFalse(TEXT("third rejected"),L.Begin(I)); J.Cancel(); K.Cancel(); int32 U=0;
          while(J.Status()==EStatus::Cleaning) J.Pump(1,U);
          while(K.Status()==EStatus::Cleaning) K.Pump(1,U); }
        Q->ReleaseRetiredSources();
    }
    { // Genuine capacity refusal (separate room budget), not just injected failure.
        auto Tiny=MakeShared<FBudget>(20000,RenderBudgetBytes);
        auto Source=Fixture(Tiny,2); auto Gate=MakeShared<FQueue>(Tiny);
        TestTrue(TEXT("small budget retains parent"),Source.IsValid());
        if(Source) { auto I=Request(Source,EMaterialType::Stone); const uint64 Prior=Tiny->Used(EPool::Voxel);
            FJob J(Gate); TestFalse(TEXT("budget capacity"),J.Begin(I));
            TestEqual(TEXT("budget rollback"),Tiny->Used(EPool::Voxel),Prior); }
    }
    for(int32 Shape : {4,5})
    {
        auto S=Fixture(B,Shape); if(!S) return false;
        auto I=Request(S,EMaterialType::Stone); I.OriginM=FVector(0.25,-0.5,1.75);
        if(Shape==5)
        {
            I.Min=I.Max=FIntVector(1,0,0);
            RuneRoomSourceMaterial::FDeclaration D; I.Materials.Resolve(0,D);
            const double Cost=D.Profile.FractureJ*0.000024*0.8*2.0;
            I.ProposedEnergyJ=Cost*64;
        }
        auto O=Run(Q,I,17,*this); Oracle(I,O,*this); if(!O) return false;
        TestEqual(TEXT("inherited-cut or removed-middle two components"),O->FragmentCount,2);
        TestEqual(TEXT("inherited-cut or removed-middle debit count"),O->RemovedCount,Shape==5 ? 1 : 0);
        if(Shape==5)
        {
            TestEqual(TEXT("partial region removes only middle"),O->Removed[0].Index,1);
            RuneRoomSourceMaterial::FDeclaration D; I.Materials.Resolve(0,D);
            TestTrue(TEXT("removal-only independently computed energy"),FMath::IsNearlyEqual(O->FractureWorkJ,D.Profile.FractureJ*0.000024*0.8*2.0,1.e-12));
        }
    }
    TestTrue(TEXT("scalar4096 allowed"),CandidateCountAllowed(4096));
    TestFalse(TEXT("scalar4097 rejected"),CandidateCountAllowed(4097));
    // 4097=17*241: no valid rectangular lattice region has this volume.
    FInitialBuilder Boundary; FSource Source4100;
    TestTrue(TEXT("4100 dimensions valid"),Boundary.Begin(B,FIntVector(41,50,2),73)==EResult::Ok);
    bool BoundaryAccepted=false; int32 BoundaryUsed=0; FCell BoundaryCell; BoundaryCell.bOccupied=true;
    while(!BoundaryAccepted) Boundary.PumpCell(FIntVector::ZeroValue,BoundaryCell,4096,BoundaryUsed,BoundaryAccepted);
    TestTrue(TEXT("4100 root committed"),Boundary.Commit(Source4100)==EResult::Ok);
    auto Over=Request(Source4100,EMaterialType::Stone); Over.Max=FIntVector(40,49,1);
    const uint64 Before4100=B->Used(EPool::Voxel); const int32 JobsBefore=Q->Jobs();
    { FJob J(Q); TestFalse(TEXT("4100 region rejected"),J.Begin(Over));
      TestTrue(TEXT("4100 candidate cap"),J.Failure()==RuneRoomSparseFracture::EFailure::CandidateCap); }
    TestEqual(TEXT("4100 no scratch reservation"),B->Used(EPool::Voxel),Before4100);
    TestEqual(TEXT("4100 no job admission"),Q->Jobs(),JobsBefore);
    // 4913 cell affected region rejected before scratch allocation.
    FInitialBuilder Builder; FSource Large; Builder.Begin(B,FIntVector(17,17,17),72);
    bool Accepted=false; int32 U; FCell V; V.bOccupied=true;
    while(!Accepted) Builder.PumpCell(FIntVector::ZeroValue,V,4096,U,Accepted);
    Builder.Commit(Large); auto Bad=Request(Large,EMaterialType::Stone); Bad.Max=FIntVector(16,16,16);
    FJob Reject(Q); TestFalse(TEXT("4913 candidate admission rejected"),Reject.Begin(Bad));
    TestTrue(TEXT("candidate cap reason"),Reject.Failure()==RuneRoomSparseFracture::EFailure::CandidateCap);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneFractureWorkR2F1,
    "Game.Runes.Physics.FullRoom.FractureWorkR2F1", EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneFractureWorkR2F1::RunTest(const FString&)
{
    auto B=MakeShared<FBudget>(); auto Q=MakeShared<FQueue>(B);
    auto S=Fixture(B,2); if(!S) { AddError(TEXT("fixture allocation")); return false; }
    auto I=Request(S,EMaterialType::Stone); I.ProposedEnergyJ=0;
    auto Reference=Run(Q,I,1,*this); if(!Reference) return false;
    const uint64 Baseline=B->Used(EPool::Voxel);
    {
        FJob J(Q); I.WorkLimit=MAX_uint64;
        TestTrue(TEXT("oversized caller limit admission"),J.Begin(I));
        TestEqual(TEXT("caller cannot override hard ceiling"),J.EffectiveWorkLimit(),JobWork);
        const int32 Steps[]={1,17,8192,3}; int32 Tick=0;
        while(J.Status()==EStatus::Running || J.Status()==EStatus::Cleaning)
        {
            int32 Used=0; const int32 Limit=Steps[Tick++%4]; const uint64 Before=J.ElementaryWork(), CleanupBefore=J.CleanupWork();
            J.Pump(Limit,Used);
            TestTrue(TEXT("mixed/clamped pump accounting"),Used>=0 && Used<=FMath::Min(Limit,4096));
            TestEqual(TEXT("exact work plus cleanup delta"),J.ElementaryWork()-Before+J.CleanupWork()-CleanupBefore,uint64(Used));
            TestTrue(TEXT("hard TOTAL includes cleanup and abandoned credit"),J.TotalWork()<=J.EffectiveWorkLimit());
            TestTrue(TEXT("execution cannot consume cleanup reserve"),J.ElementaryWork()<=J.ExecutionWorkLimit());
        }
        TestTrue(TEXT("mixed ready"),J.Status()==EStatus::Ready);
        if(J.Output()) TestEqual(TEXT("mixed deterministic work"),J.Output()->ElementaryWork,Reference->ElementaryWork);
    }
    Q->ReleaseRetiredSources();
    TestEqual(TEXT("mixed transient ownership restored"),B->Used(EPool::Voxel),Baseline);
    for(uint64 Limit : {uint64(1),uint64(17),CleanupReserve-1})
    {
        FJob J(Q); I.WorkLimit=Limit;
        TestFalse(TEXT("below cleanup envelope rejected before admission"),J.Begin(I));
        TestTrue(TEXT("small total cap exact Failed"),J.Status()==EStatus::Failed && J.Failure()==RuneRoomSparseFracture::EFailure::WorkCap);
        TestEqual(TEXT("small total allowance never increased"),J.EffectiveWorkLimit(),Limit);
        TestEqual(TEXT("small cap no work or cleanup needed"),J.TotalWork(),uint64(0));
        TestEqual(TEXT("small cap no queue admission"),Q->Jobs(),0);
        TestFalse(TEXT("small cap unpublished"),J.Output().IsValid());
    }
    for(uint64 Limit : {CleanupReserve, CleanupReserve+17, CleanupReserve+Reference->ElementaryWork-1})
    {
        FJob J(Q); I.WorkLimit=Limit;
        TestTrue(TEXT("lower ceiling admitted"),J.Begin(I));
        while(J.Status()==EStatus::Running || J.Status()==EStatus::Cleaning) { int32 Used=0; J.Pump(4096,Used); }
        TestTrue(TEXT("exact work ceiling rejection"),J.Failure()==RuneRoomSparseFracture::EFailure::WorkCap);
        TestEqual(TEXT("no ceiling overshoot"),J.ElementaryWork(),Limit-CleanupReserve);
        TestFalse(TEXT("ceiling failure unpublished"),J.Output().IsValid());
        TestEqual(TEXT("work reservation released"),Q->ReservedWork(),uint64(0));
        TestTrue(TEXT("total work within caller allowance including abandoned credit"),J.TotalWork()<=Limit);
        TestTrue(TEXT("failed input retirement retains charge"),Q->Bytes()>0);
        Q->ReleaseRetiredSources();
    }
    I.WorkLimit=CleanupReserve+Reference->ElementaryWork;
    { FJob J(Q); TestTrue(TEXT("exact completion ceiling admitted"),J.Begin(I));
      while(J.Status()==EStatus::Running || J.Status()==EStatus::Cleaning) { int32 Used=0; J.Pump(4096,Used); }
      TestTrue(TEXT("exact completion ceiling succeeds"),J.Status()==EStatus::Ready); }
    I.WorkLimit=MAX_uint64;
    { FJob J(Q),K(Q),L(Q); TestTrue(TEXT("two work owners"),J.Begin(I)&&K.Begin(I));
      TestEqual(TEXT("aggregate reserved ceilings"),Q->ReservedWork(),2*JobWork);
      TestTrue(TEXT("aggregate below hard cap"),Q->ReservedWork()<=QueueWork);
      TestFalse(TEXT("third owner refused"),L.Begin(I)); J.Cancel(); K.Cancel(); int32 Used=0;
      while(J.Status()==EStatus::Cleaning) J.Pump(1,Used);
      while(K.Status()==EStatus::Cleaning) K.Pump(1,Used); }
    Q->ReleaseRetiredSources();
    TestEqual(TEXT("all work ownership restored"),Q->ReservedWork(),uint64(0));
    Reference.Reset(); I=FInput(); S.Reset();
    TestEqual(TEXT("external source/output released"),B->Used(EPool::Voxel),uint64(0));
    return true;
}
namespace RuneRoomSparseFracture
{
struct FMemoryCleanupFixture
{
    static int32 Stage(const FJob& J) { return int32(J.Stage); }
    static bool CanGrow(const FJob& J,uint64 B) { return J.CanGrow(B); }
    static bool Clearing(const FJob& J) { return J.Builder && J.Builder->Clearing.IsValid(); }
    static bool FirstCommitted(const FJob& J) { return J.Pending && J.Pending->Fragments[0].Snapshot.IsValid(); }
    // Direct build-stage pressure fixture, deliberately bypasses operation credit only.
    // All real builder/job allocation guards and reservations remain active.
    static void BuildPressure(FJob& J)
    {
        while(!J.Pending) J.Unit();
        J.RootId=J.Input.Snapshot->SourceId(); J.Pending->FragmentCount=4;
        for(int32 I=0;I<J.Count;++I) { J.Labels[I]=I%4; J.Cuts[I]=0; }
        J.Stage=FJob::EStage::Build;
    }
    static void BuildUnit(FJob& J) { J.Unit(); }
    static bool BeforeResult(const FJob& J) { return J.Stage==FJob::EStage::Initialize && J.Cursor==J.Count && !J.Pending; }
    static bool BeforeBuilder(const FJob& J,int32 Component)
    { return J.Stage==FJob::EStage::Build && J.BuildComponent==Component && !J.Builder; }
    static bool BeforeChunk(const FJob& J,int32 Component)
    {
        return J.Stage==FJob::EStage::Build && J.BuildComponent==Component && J.Builder &&
            J.bBuildCellReady && J.BuildFace==6 && J.Builder->NextReservationBytes(J.BuildCell,J.BuildValue)>0;
    }
    static bool BeforeCommit(const FJob& J)
    { return J.Stage==FJob::EStage::Build && J.Builder && J.BuildIndex==J.Count; }
    static bool BeforePublication(const FJob& J) { return J.Stage==FJob::EStage::Finalize; }
    // One clearing chunk,128 builder slots,one final descriptor;128 full fragments.
    static constexpr uint64 MaxCleanupWork = uint64(MaxChunks+1)*16+256
        +uint64(MaxFragments)*(uint64(MaxChunks)*16+256)+3*16+256+1024;
    static_assert(MaxCleanupWork <= CleanupReserve, "cleanup fits inside whole-job reserved work");
    static uint32 NextCleanupCost(const FJob& J) { return J.CleanupCost(); }
    static uint32 CleanupCredit(const FJob& J) { return J.CleanupCredit; }
    static bool BuilderFinal(const FJob& J)
    { return J.Builder && !J.Builder->Clearing && (!J.Builder->Pending || J.Builder->CleanupCursor==MaxChunks); }

};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneFractureMemoryR2F2,
    "Game.Runes.Physics.FullRoom.FractureMemoryR2F2", EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneFractureMemoryR2F2::RunTest(const FString&)
{
    auto B=MakeShared<FBudget>(); auto Q=MakeShared<FQueue>(B);
    auto S=Fixture(B,2); if(!S) return false;
    auto I=Request(S,EMaterialType::Stone); const uint64 Baseline=B->Used(EPool::Voxel);
    auto Drain=[&](FJob& J,EStatus Target)
    {
        const uint64 CleanupBound=CleanupReserve;
        const uint64 InitialCleanup=J.CleanupWork(), InitialWork=J.ElementaryWork(), InitialBytes=Q->Bytes();
        for(int32 Limit : {0,-1})
        {
            int32 Used=-1; J.Pump(Limit,Used);
            TestEqual(TEXT("nonpositive cleanup pump no units"),Used,0);
            TestEqual(TEXT("nonpositive cleanup pump no credit"),J.CleanupWork(),InitialCleanup);
            TestEqual(TEXT("nonpositive cleanup pump no execution"),J.ElementaryWork(),InitialWork);
            TestEqual(TEXT("nonpositive cleanup pump no ownership change"),Q->Bytes(),InitialBytes);
            TestTrue(TEXT("nonpositive cleanup remains Cleaning"),J.Status()==EStatus::Cleaning);
        }
        int32 SingleUsed=0; J.Pump(1,SingleUsed);
        TestEqual(TEXT("one counted cleanup unit"),SingleUsed,1);
        TestEqual(TEXT("single cleanup exact credit"),J.CleanupWork()-InitialCleanup,uint64(1));
        int32 Steps=0; const int32 Limits[]={1,17,8192,3};
        while(J.Status()==EStatus::Cleaning && J.CleanupWork()-InitialCleanup<CleanupBound)
        {
            int32 Used=0; const uint64 Before=Q->Bytes(), WorkBefore=J.ElementaryWork(), CleanupBefore=J.CleanupWork(); const int32 Limit=Limits[Steps++%4]; J.Pump(Limit,Used);
            TestEqual(TEXT("exact split cleanup accounting"),J.ElementaryWork()-WorkBefore+J.CleanupWork()-CleanupBefore,uint64(Used));
            TestEqual(TEXT("cleanup does not spend execution ceiling"),J.ElementaryWork(),WorkBefore);
            TestTrue(TEXT("mixed clamped cleanup units"),Used>0 && Used<=FMath::Min(Limit,4096));
            TestTrue(TEXT("cleanup ownership never grows"),Q->Bytes()<=Before);
            TestFalse(TEXT("cleanup cannot publish"),J.Output().IsValid());
        }
        TestTrue(TEXT("computed cleanup credit bound"),J.CleanupWork()-InitialCleanup<=CleanupBound);
        if(!TestTrue(TEXT("exact cleanup terminal target"),J.Status()==Target)) return false;
        TestEqual(TEXT("cleanup work reservation released"),Q->ReservedWork(),uint64(0));
        TestEqual(TEXT("cleanup job ownership released"),J.OwnedBytes(),uint64(0));
        TestEqual(TEXT("cleanup queue released"),Q->Jobs(),0);
        TestTrue(TEXT("retirement remains queue charged"),Q->Retirements()>0 && Q->Bytes()>0);
        TestTrue(TEXT("retirement remains globally charged"),B->Used(EPool::Voxel)>Baseline);
        Q->ReleaseRetiredSources();
        TestEqual(TEXT("cleanup global rollback after source-owner retirement"),B->Used(EPool::Voxel),Baseline);
        TestEqual(TEXT("retirement count released"),Q->Retirements(),0);
        TestEqual(TEXT("retirement bytes released"),Q->Bytes(),uint64(0));
        return true;
    };
    for(int32 Stage=0;Stage<=6;++Stage)
    {
        FJob J(Q); if(!J.Begin(I)) return false;
        int32 Guard=0;
        while(J.Status()==EStatus::Running && FMemoryCleanupFixture::Stage(J)!=Stage && Guard++<int32(JobWork))
        { int32 Used=0; J.Pump(1,Used); TestTrue(TEXT("whole-job cap"),J.OwnedBytes()<=JobBytes); }
        TestEqual(TEXT("requested stage reached"),FMemoryCleanupFixture::Stage(J),Stage);
        TestTrue(TEXT("exact remaining bytes allowed"),FMemoryCleanupFixture::CanGrow(J,JobBytes-J.OwnedBytes()));
        TestFalse(TEXT("one byte over cap refused"),FMemoryCleanupFixture::CanGrow(J,JobBytes-J.OwnedBytes()+1));
        J.Cancel(); TestTrue(TEXT("cancel enters draining state"),J.Status()==EStatus::Cleaning); if(!Drain(J,EStatus::Cancelled)) return false;
    }
    for(int32 Point=0;Point<2;++Point)
    {
        FJob J(Q); if(!J.Begin(I)) return false;
        int32 Guard=0;
        while(J.Status()==EStatus::Running && Guard++<int32(JobWork))
        {
            if(Point==0 ? FMemoryCleanupFixture::Clearing(J) : FMemoryCleanupFixture::FirstCommitted(J)) break;
            int32 Used=0; J.Pump(1,Used);
        }
        TestTrue(TEXT("exact builder cancellation point reached"),Point==0 ? FMemoryCleanupFixture::Clearing(J) : FMemoryCleanupFixture::FirstCommitted(J));
        J.Cancel();
        if(Point==0)
        {
            TestEqual(TEXT("builder clearing drain costs16"),FMemoryCleanupFixture::NextCleanupCost(J),uint32(16));
            bool ReachedFinal=false;
            for(uint64 GuardWork=0;J.Status()==EStatus::Cleaning && GuardWork<CleanupReserve;++GuardWork)
            {
                if(FMemoryCleanupFixture::BuilderFinal(J)) { ReachedFinal=true; break; }
                int32 Used=0; J.Pump(1,Used);
            }
            if(!TestTrue(TEXT("builder final descriptor boundary observed"),ReachedFinal)) return false;
            TestEqual(TEXT("builder final costs256"),FMemoryCleanupFixture::NextCleanupCost(J),uint32(256));
            TestEqual(TEXT("builder branch starts without inherited cleanup credit"),FMemoryCleanupFixture::CleanupCredit(J),uint32(0));
        }
        if(!Drain(J,EStatus::Cancelled)) return false;
        TestTrue(TEXT("cancel execution plus cleanup within total allowance"),J.TotalWork()<=J.EffectiveWorkLimit());
        TestTrue(TEXT("cancel cleanup within reserved512Ki"),J.CleanupWork()<=CleanupReserve);
        TestTrue(TEXT("cancel cleanup within derived maximum envelope"),J.CleanupWork()<=FMemoryCleanupFixture::MaxCleanupWork);
    }
    for(int32 Fault=1;Fault<=9;++Fault)
    {
        B->FailReservationAfter(Fault); FJob J(Q); const bool Begun=J.Begin(I);
        if(Begun) while(J.Status()==EStatus::Running) { int32 Used=0; J.Pump(4096,Used); }
        B->FailReservationAfter(INDEX_NONE);
        if(J.Status()==EStatus::Cleaning) { if(!Drain(J,EStatus::Failed)) return false; }
        else
        {
            TestTrue(TEXT("fault after allocation range can complete"),J.Status()==EStatus::Ready || J.Status()==EStatus::Failed);
            if(J.Status()==EStatus::Ready) { /* publication retained until this iteration owner exits */ }
        }
    }
    { // Real descriptor/chunk allocation pressure; global pool has headroom.
        auto PB=MakeShared<FBudget>(); auto PQ=MakeShared<FQueue>(PB);
        FInitialBuilder RootBuilder; FSource PS;
        TestTrue(TEXT("pressure root begin"),RootBuilder.Begin(PB,FIntVector(64,64,128),91)==EResult::Ok);
        FCell V; V.bOccupied=true;
        for(int32 Cell=0;Cell<RuneRoomSparseVoxel::MaxCells;++Cell)
        {
            bool Accepted=false; int32 Used=0;
            while(!Accepted) if(RootBuilder.PumpCell(FIntVector(Cell%64,(Cell/64)%64,Cell/4096),V,4096,Used,Accepted)!=EResult::Ok) return false;
        }
        TestTrue(TEXT("pressure root commit"),RootBuilder.Commit(PS)==EResult::Ok);
        auto PressureInput=Request(PS,EMaterialType::Stone); const uint64 Prior=PB->Used(EPool::Voxel);
        FJob J(PQ); TestTrue(TEXT("pressure job admitted"),J.Begin(PressureInput)); FMemoryCleanupFixture::BuildPressure(J);
        int32 Guard=0;
        while(J.Status()==EStatus::Running && Guard++<32*RuneRoomSparseVoxel::MaxCells)
        { FMemoryCleanupFixture::BuildUnit(J); TestTrue(TEXT("real allocation never crosses 8MiB"),J.OwnedBytes()<=JobBytes); }
        TestTrue(TEXT("actual allocations refused by job byte cap"),J.Status()==EStatus::Cleaning && J.Failure()==RuneRoomSparseFracture::EFailure::Budget);
        TestTrue(TEXT("global pool still has headroom"),PB->Used(EPool::Voxel)+FSnapshot::ChunkChargeBytes()<VoxelBudgetBytes);
        TestFalse(TEXT("pressure cannot partially publish"),J.Output().IsValid());
        const uint64 PressureCleanupStart=J.CleanupWork();
        const uint64 PressureCleanupBound=CleanupReserve;
        while(J.Status()==EStatus::Cleaning && J.CleanupWork()-PressureCleanupStart<PressureCleanupBound) { int32 Used=0; J.Pump(1,Used); }
        if(!TestTrue(TEXT("pressure exact Failed terminal"),J.Status()==EStatus::Failed)) return false;
        TestEqual(TEXT("pressure live work released"),PQ->ReservedWork(),uint64(0));
        TestEqual(TEXT("pressure job ownership released"),J.OwnedBytes(),uint64(0));
        TestTrue(TEXT("pressure retirement charged"),PQ->Bytes()>0);
        PQ->ReleaseRetiredSources();
        TestEqual(TEXT("pressure ownership rollback"),PB->Used(EPool::Voxel),Prior);
    }
    FOutput Retained;
    { FJob J(Q); TestTrue(TEXT("retained begin"),J.Begin(I));
      while(J.Status()==EStatus::Running || J.Status()==EStatus::Cleaning) { int32 Used=0; J.Pump(4096,Used); }
      Retained=J.Output(); TestTrue(TEXT("retained exact Ready terminal"),J.Status()==EStatus::Ready);
      TestTrue(TEXT("retained output published"),Retained.IsValid()); }
    TestEqual(TEXT("published job leaves queue"),Q->Bytes(),uint64(0));
    TestTrue(TEXT("published descriptors/chunks globally retained"),B->Used(EPool::Voxel)>Baseline);
    Retained.Reset(); TestEqual(TEXT("last output owner releases charges"),B->Used(EPool::Voxel),Baseline);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneFractureReconcileR2G,
    "Game.Runes.Physics.FullRoom.FractureReconcileR2G", EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRuneFractureReconcileR2G::RunTest(const FString&)
{
    auto B=MakeShared<FBudget>(); auto Q=MakeShared<FQueue>(B);
    auto S=Fixture(B,2); if(!S) return false;
    auto I=Request(S,EMaterialType::Stone); I.ProposedEnergyJ=0;
    const uint64 Baseline=B->Used(EPool::Voxel);
    const uint64 CleanupBound=CleanupReserve;
    auto DrainFailure=[&](FJob& J,uint64 Prior)
    {
        const uint64 Start=J.CleanupWork(); int32 Tick=0; const int32 Limits[]={1,17,8192,3};
        while(J.Status()==EStatus::Cleaning && J.CleanupWork()-Start<CleanupBound)
        {
            int32 Used=0; const int32 Limit=Limits[Tick++%4];
            const uint64 Work=J.ElementaryWork(), Cleanup=J.CleanupWork(), Bytes=Q->Bytes();
            J.Pump(Limit,Used);
            TestTrue(TEXT("named fault cleanup clamp"),Used>0 && Used<=FMath::Min(Limit,4096));
            TestEqual(TEXT("named fault exact cleanup accounting"),J.CleanupWork()-Cleanup,uint64(Used));
            TestEqual(TEXT("named fault execution unchanged"),J.ElementaryWork(),Work);
            TestTrue(TEXT("named fault ownership nonincreasing"),Q->Bytes()<=Bytes);
            TestFalse(TEXT("named fault never publishes"),J.Output().IsValid());
        }
        if(!TestTrue(TEXT("named fault finite exact Failed"),J.Status()==EStatus::Failed)) return false;
        TestTrue(TEXT("named fault credit bound"),J.CleanupWork()-Start<=CleanupBound);
        TestTrue(TEXT("named fault Budget reason"),J.Failure()==RuneRoomSparseFracture::EFailure::Budget);
        TestEqual(TEXT("named fault live jobs released"),Q->Jobs(),0);
        TestEqual(TEXT("named fault live work released"),Q->ReservedWork(),uint64(0));
        TestEqual(TEXT("named fault job bytes released"),J.OwnedBytes(),uint64(0));
        TestEqual(TEXT("named fault admitted input retired"),Q->Retirements(),1);
        TestTrue(TEXT("named fault retirement still charged"),Q->Bytes()>0);
        Q->ReleaseRetiredSources();
        TestEqual(TEXT("named fault retirement slots restored"),Q->Retirements(),0);
        TestEqual(TEXT("named fault queue restored"),Q->Bytes(),uint64(0));
        TestEqual(TEXT("named fault global baseline"),B->Used(EPool::Voxel),Prior);
        return true;
    };
    {
        FJob J(Q); B->FailReservationAfter(0); const bool Begun=J.Begin(I); B->FailReservationAfter(INDEX_NONE);
        TestFalse(TEXT("named admission scratch refusal"),Begun);
        TestTrue(TEXT("scratch refusal exact Failed Budget"),J.Status()==EStatus::Failed && J.Failure()==RuneRoomSparseFracture::EFailure::Budget);
        TestEqual(TEXT("scratch refusal no admission"),Q->Jobs(),0);
        TestEqual(TEXT("scratch refusal no retirement"),Q->Retirements(),0);
        TestEqual(TEXT("scratch refusal global baseline"),B->Used(EPool::Voxel),Baseline);
    }
    for(int32 Boundary=0; Boundary<6; ++Boundary)
    {
        FJob J(Q); if(!J.Begin(I)) return false;
        bool Reached=false; int32 Guard=0;
        while(J.Status()==EStatus::Running && Guard++<int32(JobWork))
        {
            Reached=Boundary==0 ? FMemoryCleanupFixture::BeforeResult(J)
                : Boundary==1 || Boundary==2 ? FMemoryCleanupFixture::BeforeBuilder(J,0)
                : Boundary==3 ? FMemoryCleanupFixture::BeforeChunk(J,0)
                : Boundary==4 ? FMemoryCleanupFixture::BeforeBuilder(J,1)
                : FMemoryCleanupFixture::BeforeChunk(J,1);
            if(Reached) break;
            int32 Used=0; J.Pump(1,Used);
        }
        const TCHAR* Names[]={TEXT("observed result reservation"),TEXT("observed first staging reservation"),TEXT("observed descriptor after staging"),TEXT("observed first chunk reservation"),TEXT("observed later component staging"),TEXT("observed later component chunk")};
        if(!TestTrue(Names[Boundary],Reached)) { J.Cancel(); int32 Used=0; while(J.Status()==EStatus::Cleaning) J.Pump(4096,Used); Q->ReleaseRetiredSources(); return false; }
        B->FailReservationAfter(Boundary==2 ? 1 : 0);
        while(J.Status()==EStatus::Running) { int32 Used=0; J.Pump(1,Used); }
        B->FailReservationAfter(INDEX_NONE);
        if(!DrainFailure(J,Baseline)) return false;
    }
    FInitialBuilder Builder; FSource Line;
    if(Builder.Begin(B,FIntVector(17,1,1),71)!=EResult::Ok) return false;
    for(int32 X=0; X<17; ++X)
    {
        FCell V; V.bOccupied=true; bool Accepted=false; int32 Used=0;
        while(!Accepted) if(Builder.PumpCell(FIntVector(X,0,0),V,4096,Used,Accepted)!=EResult::Ok) return false;
    }
    if(Builder.Commit(Line)!=EResult::Ok) return false;
    auto LI=Request(Line,EMaterialType::Stone); LI.Max=FIntVector(16,0,0); LI.ProposedEnergyJ=0;
    const uint64 LineBaseline=B->Used(EPool::Voxel);
    {
        FJob J(Q); if(!J.Begin(LI)) return false;
        int32 ChunkBoundaries=0,Guard=0; bool AtLaterChunk=false,WasAtChunk=false;
        while(J.Status()==EStatus::Running && Guard++<int32(JobWork))
        {
            const bool AtChunk=FMemoryCleanupFixture::BeforeChunk(J,0);
            if(AtChunk && !WasAtChunk && ++ChunkBoundaries==2) { AtLaterChunk=true; break; }
            WasAtChunk=AtChunk; int32 Used=0; J.Pump(1,Used);
        }
        if(!TestTrue(TEXT("observed second spatial chunk reservation"),AtLaterChunk)) { J.Cancel(); int32 Used=0; while(J.Status()==EStatus::Cleaning) J.Pump(4096,Used); Q->ReleaseRetiredSources(); return false; }
        B->FailReservationAfter(0);
        while(J.Status()==EStatus::Running) { int32 Used=0; J.Pump(1,Used); }
        B->FailReservationAfter(INDEX_NONE);
        if(!DrainFailure(J,LineBaseline)) return false;
    }
    for(int32 Boundary=0; Boundary<2; ++Boundary)
    {
        FJob J(Q); if(!J.Begin(LI)) return false;
        int32 Guard=0; bool Reached=false;
        while(J.Status()==EStatus::Running && Guard++<int32(JobWork))
        {
            Reached=Boundary==0 ? FMemoryCleanupFixture::BeforeCommit(J) : FMemoryCleanupFixture::BeforePublication(J);
            if(Reached) break;
            int32 Used=0; J.Pump(1,Used);
        }
        if(!TestTrue(TEXT("observed nonallocating transfer boundary"),Reached)) { J.Cancel(); int32 Used=0; while(J.Status()==EStatus::Cleaning) J.Pump(4096,Used); Q->ReleaseRetiredSources(); return false; }
        TestFalse(TEXT("transfer not partially published"),J.Output().IsValid());
        B->FailReservationAfter(0);
        while(J.Status()==EStatus::Running || J.Status()==EStatus::Cleaning) { int32 Used=0; J.Pump(17,Used); }
        B->FailReservationAfter(INDEX_NONE);
        TestTrue(TEXT("commit/publication needs no fresh reservation"),J.Status()==EStatus::Ready);
        TestTrue(TEXT("whole set published after transfer"),J.Output().IsValid());
        TestEqual(TEXT("published transfer queue empty"),Q->Bytes(),uint64(0));
        TestEqual(TEXT("published transfer work empty"),Q->ReservedWork(),uint64(0));
    }
    TestEqual(TEXT("transfer outputs released explicitly at owner scope"),B->Used(EPool::Voxel),LineBaseline);
    {
        FJob J(Q); if(!J.Begin(LI)) return false;
        J.Cancel(); B->FailReservationAfter(0);
        const uint64 Start=J.CleanupWork();
        while(J.Status()==EStatus::Cleaning && J.CleanupWork()-Start<CleanupBound) { int32 Used=0; J.Pump(17,Used); }
        B->FailReservationAfter(INDEX_NONE);
        if(!TestTrue(TEXT("retirement transfer exact Cancelled"),J.Status()==EStatus::Cancelled)) return false;
        TestFalse(TEXT("retirement never publishes"),J.Output().IsValid());
        TestEqual(TEXT("retirement transfer work released"),Q->ReservedWork(),uint64(0));
        TestEqual(TEXT("retirement transfer one owner"),Q->Retirements(),1);
        B->FailReservationAfter(0); Q->ReleaseRetiredSources(); B->FailReservationAfter(INDEX_NONE);
        TestEqual(TEXT("retirement release needs no reservation"),Q->Bytes(),uint64(0));
        TestEqual(TEXT("retirement transfer global rollback"),B->Used(EPool::Voxel),LineBaseline);
    }
    return true;
}

#endif
