#include "RuneRoomMeshJobs.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
namespace
{
using namespace RuneRoomMeshJobs;
FSource Source(const TSharedRef<FBudget>& B,int32 Shape)
{
    FInitialBuilder Builder; FSource S;
    if(Builder.Begin(B,FIntVector(17,3,2),101)!=RuneRoomSparseVoxel::EResult::Ok) return S;
    for(int32 Z=0; Z<2; ++Z) for(int32 Y=0; Y<3; ++Y) for(int32 X=0; X<17; ++X)
    {
        FCell V; V.bOccupied=Shape==0 || (X+Y+Z)%2==0;
        V.Material=uint8(Y%2); V.InteriorFaces=uint8(X==0 ? 1 : 0);
        bool Accepted=false; int32 Used=0;
        while(!Accepted) if(Builder.PumpCell(FIntVector(X,Y,Z),V,4096,Used,Accepted)!=RuneRoomSparseVoxel::EResult::Ok) return S;
    }
    Builder.Commit(S); return S;
}
FInput Input(const FSource& S,const TSharedRef<FRevisionToken>& Token)
{
    auto Map=MakeShared<FMapping>(); Map->OriginalRoot=S;
    Map->Sections[0]={true,11}; Map->Sections[1]={true,22};
    FInput I; I.Snapshot=S; I.Mapping=Map; I.Token=Token; I.Generation=Token->Generation; I.Revision=S->Revision();
    I.CellSizeM=FVector(0.02,0.03,0.04); I.OriginM=FVector(1,-2,3);
    I.Rotation=FQuat(FVector(0,0,1),0.4); return I;
}
void Drain(FJob& J,FAutomationTestBase& T);
FOutput Run(const TSharedRef<FBudget>& B,const FInput& I,int32 Step,FAutomationTestBase& T)
{
    FJob J(B); if(!J.Begin(I)) { T.AddError(TEXT("mesh admission")); return {}; }
    T.TestTrue(TEXT("dirty halo enqueue"),J.Dirty(FIntVector::ZeroValue));
    T.TestTrue(TEXT("dirty dedup"),J.Dirty(FIntVector::ZeroValue));
    T.TestEqual(TEXT("two valid halo chunks"),J.PendingChunks(),2);
    int32 Guard=0;
    while(J.Status()==EStatus::Running && Guard++<4000000)
    {
        int32 Used=0,Completed=0; const uint64 Before=J.Work(); J.Pump(Step,Used,Completed);
        T.TestTrue(TEXT("mesh face-mask pump cap"),Used>0 && Used<=FMath::Min(Step,4096));
        T.TestEqual(TEXT("mesh exact work delta"),J.Work()-Before,uint64(Used));
        T.TestTrue(TEXT("mesh completion cap"),Completed>=0 && Completed<=4);
        T.TestTrue(TEXT("render pool cap"),B->Used(EPool::Render)<=RenderBudgetBytes);
    }
    T.TestTrue(TEXT("mesh exact Ready"),J.Status()==EStatus::Ready);
    auto Output=J.Output(); Drain(J,T); J.ReleaseRetired(); return Output;
}
void Drain(FJob& J,FAutomationTestBase& T)
{
    int32 Guard=0;
    while(J.IsCleaning() && Guard++<30000)
    {
        int32 U=0,C=0; const uint64 Before=J.Work(); J.Pump(17,U,C);
        T.TestTrue(TEXT("staged cleanup positive bounded charge"),U>0 && U<=17);
        T.TestEqual(TEXT("staged cleanup exact charged delta"),J.Work()-Before,uint64(U));
        T.TestEqual(TEXT("staged cleanup no completions"),C,0);
    }
    T.TestFalse(TEXT("staged cleanup terminates"),J.IsCleaning());
}
FSource Checker(const TSharedRef<FBudget>& B)
{
    FInitialBuilder Builder; FSource S;
    if(Builder.Begin(B,FIntVector(16,16,16),303)!=RuneRoomSparseVoxel::EResult::Ok) return S;
    for(int32 Z=0; Z<16; ++Z) for(int32 Y=0; Y<16; ++Y) for(int32 X=0; X<16; ++X)
    {
        FCell V; V.bOccupied=((X+Y+Z)%2)==0;
        bool Accepted=false; int32 U=0;
        while(!Accepted) if(Builder.PumpCell(FIntVector(X,Y,Z),V,4096,U,Accepted)!=RuneRoomSparseVoxel::EResult::Ok) return S;
    }
    Builder.Commit(S); return S;
}
void Oracle(const FInput& I,const FOutput& O,FAutomationTestBase& T)
{
    if(!O) { T.AddError(TEXT("mesh missing output")); return; }
    int32 Seen[102*6]={};
    T.TestEqual(TEXT("dirty FIFO first"),O->Chunks[0]->Chunk,FIntVector(0,0,0));
    T.TestEqual(TEXT("dirty FIFO second"),O->Chunks[1]->Chunk,FIntVector(1,0,0));
    for(int32 K=0; K<O->Count; ++K)
    {
        const auto& M=*O->Chunks[K]; T.TestTrue(TEXT("chunk quad cap"),M.QuadCount<=MaxQuads);
        for(int32 Q=0; Q<M.QuadCount; ++Q)
        {
            const auto& R=M.Quads[Q];
            if(R.Face>=6 || R.Width<1 || R.Width>16 || R.Height<1 || R.Height>16)
            { T.AddError(TEXT("bounded quad dimensions")); return; }
            const int32 Axis=R.Face/2,A=(Axis+1)%3,B=(Axis+2)%3;
            for(int32 V=0; V<R.Height; ++V) for(int32 U=0; U<R.Width; ++U)
            {
                FIntVector C=R.Cell; C[A]+=U; C[B]+=V; int32 Index=0; FCell Cell,Neighbor; FIntVector N;
                if(!I.Snapshot->Index(C,Index)) { T.AddError(TEXT("quad outside lattice")); return; }
                I.Snapshot->Read(C,Cell); ++Seen[Index*6+R.Face];
                T.TestTrue(TEXT("quad occupied face"),Cell.bOccupied);
                T.TestTrue(TEXT("no internal or crosschunk seam face"),!I.Snapshot->Neighbor(C,EFace(R.Face),N) || (I.Snapshot->Read(N,Neighbor) && !Neighbor.bOccupied));
                T.TestEqual(TEXT("original section merge provenance"),R.Key.OriginalSection,Cell.Material);
                T.TestEqual(TEXT("stable root provenance"),R.Key.Root,uint64(101));
                T.TestEqual(TEXT("mapped material merge key"),R.Key.Material,I.Mapping->Sections[Cell.Material].MaterialKey);
                T.TestEqual(TEXT("interior exterior merge key"),R.Key.bInterior,(Cell.InteriorFaces&(1<<R.Face))!=0);
                T.TestEqual(TEXT("quad never crosses chunk"),C[A]/16,R.Cell[A]/16);
                T.TestEqual(TEXT("quad never crosses chunk other axis"),C[B]/16,R.Cell[B]/16);
            }
            FVector Normal=FVector::ZeroVector; Normal[Axis]=(R.Face&1) ? 1 : -1;
            Normal=I.Rotation.RotateVector(Normal);
            const auto& V0=M.Vertices[Q*4]; const auto& V1=M.Vertices[Q*4+1]; const auto& V2=M.Vertices[Q*4+2];
            T.TestTrue(TEXT("axis normal"),V0.Normal.Equals(Normal,1.e-12));
            const uint32 I0=M.Indices[Q*6],I1=M.Indices[Q*6+1],I2=M.Indices[Q*6+2];
            if(I0>=uint32(M.QuadCount*4) || I1>=uint32(M.QuadCount*4) || I2>=uint32(M.QuadCount*4)) { T.AddError(TEXT("bounded triangle indices")); return; }
            const FVector Cross=FVector::CrossProduct(M.Vertices[I1].PositionM-M.Vertices[I0].PositionM,M.Vertices[I2].PositionM-M.Vertices[I0].PositionM);
            T.TestTrue(TEXT("outward winding"),FVector::DotProduct(Cross,Normal)>0);
            T.TestTrue(TEXT("projected UV width"),FMath::IsNearlyEqual(V1.UV.X-V0.UV.X,R.Width*I.CellSizeM[A],1.e-12));
            T.TestTrue(TEXT("projected UV height"),FMath::IsNearlyEqual(V2.UV.Y-V1.UV.Y,R.Height*I.CellSizeM[B],1.e-12));
        }
    }
    for(int32 Index=0; Index<102; ++Index)
    {
        FIntVector C,N; FCell V,W; I.Snapshot->Coordinates(Index,C); I.Snapshot->Read(C,V);
        for(int32 Face=0; Face<6; ++Face)
        {
            const bool Exposed=V.bOccupied && (!I.Snapshot->Neighbor(C,EFace(Face),N) || (I.Snapshot->Read(N,W) && !W.bOccupied));
            T.TestEqual(TEXT("full exposed face exact oracle"),Seen[Index*6+Face],Exposed ? 1 : 0);
        }
    }
}
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FChunkMeshOracle,"Game.Runes.Physics.FullRoom.ChunkMeshOracle",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FChunkMeshOracle::RunTest(const FString&)
{
    for(int32 Shape : {0,1})
    {
        auto B=MakeShared<FBudget>(); auto S=Source(B,Shape); if(!S) return false;
        auto Token=MakeShared<FRevisionToken>(); auto I=Input(S,Token);
        auto A=Run(B,I,1,*this); Oracle(I,A,*this);
        if(!A) return false;
        for(int32 Step : {17,4096})
        {
            auto Other=Run(B,I,Step,*this); Oracle(I,Other,*this); if(!Other) return false;
            TestEqual(TEXT("deterministic chunk count"),Other->Count,A->Count);
            for(int32 K=0; K<A->Count; ++K)
            {
                TestEqual(TEXT("deterministic quad count"),Other->Chunks[K]->QuadCount,A->Chunks[K]->QuadCount);
                for(int32 Q=0; Q<A->Chunks[K]->QuadCount; ++Q)
                {
                    const auto& X=A->Chunks[K]->Quads[Q]; const auto& Y=Other->Chunks[K]->Quads[Q];
                    TestTrue(TEXT("deterministic greedy geometry/key"),X.Cell==Y.Cell && X.Width==Y.Width && X.Height==Y.Height && X.Face==Y.Face && X.Key==Y.Key);
                }
            }
        }
        if(Shape==0)
        {
            TestTrue(TEXT("greedy merges reduce full solid faces"),A->Chunks[0]->QuadCount<100);
            auto Current=I;
            for(int32 Depth=0; Depth<2; ++Depth)
            {
                FEdit Edit; FSource Child; FCell Empty;
                if(Edit.Begin(Current.Snapshot)!=RuneRoomSparseVoxel::EResult::Ok || Edit.Set(FIntVector(15-Depth,1,0),Empty)!=RuneRoomSparseVoxel::EResult::Ok || Edit.Commit(Child)!=RuneRoomSparseVoxel::EResult::Ok) return false;
                Current.Snapshot=Child; Current.Revision=Child->Revision();
                auto Changed=Run(B,Current,17,*this); Oracle(Current,Changed,*this);
            }
        }
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeshBudget,"Game.Runes.Physics.FullRoom.MeshBudget",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMeshBudget::RunTest(const FString&)
{
    auto B=MakeShared<FBudget>(); auto S=Source(B,0); if(!S) return false;
    auto Token=MakeShared<FRevisionToken>(); auto I=Input(S,Token);
    auto Prior=Run(B,I,4096,*this); if(!Prior) return false;
    const uint64 Baseline=B->Used(EPool::Render);
    {
        FJob J(B); TestTrue(TEXT("incremental prior begin"),J.Begin(I,Prior));
        TestTrue(TEXT("incremental dirty single chunk"),J.Dirty(FIntVector(1,0,0),false));
        while(J.Status()==EStatus::Running) { int32 U,C; J.Pump(17,U,C); }
        TestTrue(TEXT("incremental exact Ready"),J.Status()==EStatus::Ready);
        auto Updated=J.Output();
        TestTrue(TEXT("incremental retains clean chunk buffer"),Updated && Updated->Chunks[0]==Prior->Chunks[0]);
        TestTrue(TEXT("incremental replaces only dirty chunk"),Updated && Updated->Chunks[1]!=Prior->Chunks[1]);
        Oracle(I,Updated,*this);
    }
    TestEqual(TEXT("incremental output owner release"),B->Used(EPool::Render),Baseline);
    for(int32 Fault : {0,1,2})
    {
        FJob J(B); B->FailReservationAfter(Fault); const bool Begun=J.Begin(I,Prior);
        if(Begun) { J.Dirty(FIntVector::ZeroValue); while(J.Status()==EStatus::Running) { int32 U,C; J.Pump(4096,U,C); } }
        B->FailReservationAfter(INDEX_NONE); Drain(J,*this); J.ReleaseRetired();
        TestTrue(TEXT("named staging/result/chunk reserve failure"),J.Status()==EStatus::Failed && J.Failure()==RuneRoomMeshJobs::EFailure::Budget);
        TestTrue(TEXT("reservation failure retains prior publication"),J.Output()==Prior);
        TestEqual(TEXT("reservation rollback"),B->Used(EPool::Render),Baseline);
    }
    {
        FJob J(B); TestTrue(TEXT("cancel mesh begin"),J.Begin(I,Prior)); J.Dirty(FIntVector::ZeroValue);
        int32 U=0,C=0; J.Pump(4096,U,C);
        J.Pump(0,U,C); TestEqual(TEXT("zero work"),U,0); J.Pump(-1,U,C); TestEqual(TEXT("negative work"),U,0);
        J.Cancel(); Drain(J,*this); J.ReleaseRetired(); TestTrue(TEXT("cancel exact terminal"),J.Status()==EStatus::Cancelled);
        TestTrue(TEXT("cancel retains prior"),J.Output()==Prior); TestEqual(TEXT("cancel rollback"),B->Used(EPool::Render),Baseline);
    }
    {
        FJob J(B); TestTrue(TEXT("stale mesh begin"),J.Begin(I,Prior)); J.Dirty(FIntVector::ZeroValue);
        int32 U,C; J.Pump(4096,U,C); ++Token->Generation; J.Pump(4096,U,C); Drain(J,*this); J.ReleaseRetired();
        TestTrue(TEXT("stale rejects publication"),J.Status()==EStatus::Stale && J.Output()==Prior);
        TestEqual(TEXT("stale rollback"),B->Used(EPool::Render),Baseline); --Token->Generation;
    }
    {
        FJob J(B); auto Bad=I; ++Bad.Revision;
        TestFalse(TEXT("snapshot revision admission rejection"),J.Begin(Bad,Prior));
        TestTrue(TEXT("revision failure retains prior"),J.Output()==Prior);
    }
    {
        FSource Large; if(FSnapshot::Create(B,FIntVector(64,64,128),202,Large)!=RuneRoomSparseVoxel::EResult::Ok) return false;
        auto LI=Input(Large,Token); FJob J(B); if(!J.Begin(LI)) return false;
        for(int32 Z=0; Z<8; ++Z) for(int32 Y=0; Y<4; ++Y) for(int32 X=0; X<4; ++X)
        {
            TestTrue(TEXT("full FIFO halo enqueue"),J.Dirty(FIntVector(X,Y,Z)));
            TestTrue(TEXT("full FIFO duplicate accepted"),J.Dirty(FIntVector(X,Y,Z)));
        }
        TestEqual(TEXT("full FIFO 128 unique slots"),J.PendingChunks(),128);
        J.Cancel(); TestTrue(TEXT("full FIFO retired staging charged"),J.HasRetired()); Drain(J,*this); J.ReleaseRetired();
        TestEqual(TEXT("full FIFO retirement rollback"),B->Used(EPool::Render),Baseline);
        FJob Empty(B); TestTrue(TEXT("coverage admission"),Empty.Begin(LI)); int32 U,C; Empty.Pump(4096,U,C);
        TestTrue(TEXT("missing full source dirty coverage rejects"),Empty.Status()==EStatus::Failed && Empty.Failure()==RuneRoomMeshJobs::EFailure::Input);
        Drain(Empty,*this); Empty.ReleaseRetired();
        FJob Wrong(B); TestFalse(TEXT("prior dimensions mismatch rejects"),Wrong.Begin(LI,Prior));
    }
    {
        FEdit Edit; FSource Child; FCell V,Empty;
        I.Snapshot->Read(FIntVector(14,1,0),V); V.InteriorFaces|=2;
        if(Edit.Begin(I.Snapshot)!=RuneRoomSparseVoxel::EResult::Ok || Edit.Set(FIntVector(14,1,0),V)!=RuneRoomSparseVoxel::EResult::Ok ||
            Edit.Set(FIntVector(15,1,0),Empty)!=RuneRoomSparseVoxel::EResult::Ok || Edit.Commit(Child)!=RuneRoomSparseVoxel::EResult::Ok) return false;
        auto Changed=I; Changed.Snapshot=Child; Changed.Revision=Child->Revision();
        auto O=Run(B,Changed,17,*this); Oracle(Changed,O,*this);
        bool Found=false;
        if(O) for(int32 K=0; K<O->Count; ++K) for(int32 Q=0; Q<O->Chunks[K]->QuadCount; ++Q)
        {
            const auto& R=O->Chunks[K]->Quads[Q];
            if(R.Face==1 && R.Cell==FIntVector(14,1,0)) Found=R.Key.bInterior && R.Key.OriginalSection==1 && R.Key.Root==101;
        }
        TestTrue(TEXT("newly exposed inherited cut provenance"),Found);
    }
    {
        FJob J(B); if(!J.Begin(I,Prior) || !J.Dirty(FIntVector::ZeroValue,false)) return false;
        int32 U=0,C=0; ++Token->Generation;
        J.Pump(1,U,C);
        TestEqual(TEXT("tiny validation debit"),U,1);
        TestTrue(TEXT("partial validation cannot publish"),J.Output()==Prior && J.Status()==EStatus::Running);
        int32 Guard=0;
        while(J.Status()==EStatus::Running && Guard++<1024) J.Pump(1,U,C);
        TestTrue(TEXT("prepaid tiny stale validation terminates"),J.Status()==EStatus::Stale && J.Output()==Prior);
        Drain(J,*this); J.ReleaseRetired(); --Token->Generation;
        TestEqual(TEXT("tiny stale lifecycle rollback"),B->Used(EPool::Render),Baseline);
    }
    {
        FJob J(B); if(!J.Begin(I,Prior) || !J.Dirty(FIntVector::ZeroValue,false)) return false;
        // Result/prior/Building allocation complete, then abort midway mask/vertex work.
        int32 U,C; J.Pump(4096,U,C); J.Pump(4096,U,C);
        const uint64 Charged=B->Used(EPool::Render); J.Cancel();
        TestEqual(TEXT("mid Building cancel retains charged buffers"),B->Used(EPool::Render),Charged);
        J.ReleaseRetired(); TestEqual(TEXT("cleaning refuses early external release"),B->Used(EPool::Render),Charged);
        Drain(J,*this);
        TestTrue(TEXT("inherited prior survives pending descriptor drain"),J.Output()==Prior && Prior->Chunks[0]->QuadCount>0);
        J.ReleaseRetired(); TestEqual(TEXT("mid Building finite cleanup rollback"),B->Used(EPool::Render),Baseline);
    }
    auto Tiny=MakeShared<FBudget>(VoxelBudgetBytes,1); auto TS=Source(Tiny,0); if(!TS) return false;
    auto TI=Input(TS,Token); FJob Reject(Tiny);
    TestFalse(TEXT("real render capacity refusal"),Reject.Begin(TI));
    TestEqual(TEXT("real capacity rollback"),Tiny->Used(EPool::Render),uint64(0));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeshRetirement,"Game.Runes.Physics.FullRoom.MeshRetirement",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMeshRetirement::RunTest(const FString&)
{
    auto B=MakeShared<FBudget>(); auto S=Checker(B); if(!S) return false;
    auto Token=MakeShared<FRevisionToken>(); auto I=Input(S,Token);
    int32 Expected=0;
    // Independent integer lattice enumeration, not mesher Neighbor/Read/greedy logic.
    const int32 DX[6]={-1,1,0,0,0,0},DY[6]={0,0,-1,1,0,0},DZ[6]={0,0,0,0,-1,1};
    for(int32 Z=0; Z<16; ++Z) for(int32 Y=0; Y<16; ++Y) for(int32 X=0; X<16; ++X)
        if((X+Y+Z)%2==0) for(int32 F=0; F<6; ++F)
        {
            const int32 NX=X+DX[F],NY=Y+DY[F],NZ=Z+DZ[F];
            if(NX<0 || NY<0 || NZ<0 || NX>=16 || NY>=16 || NZ>=16 || (NX+NY+NZ)%2!=0) ++Expected;
        }
    TestEqual(TEXT("independent checkerboard exposed faces"),Expected,12288);
    FOutput O;
    {
        FJob J(B); if(!J.Begin(I) || !J.Dirty(FIntVector::ZeroValue,false)) return false;
        int32 Guard=0,Total=0;
        while(J.Status()==EStatus::Running && Guard++<300000)
        { int32 U,C; J.Pump(4096,U,C); Total+=C; TestTrue(TEXT("checker completion cap"),C>=0 && C<=4); }
        TestTrue(TEXT("checker exact Ready"),J.Status()==EStatus::Ready);
        O=J.Output(); if(!O || O->Count!=1) return false;
        TestEqual(TEXT("checker nonempty exact quad count"),O->Chunks[0]->QuadCount,Expected);
        int32 Seen[4096*6]={};
        for(int32 Q=0; Q<O->Chunks[0]->QuadCount; ++Q)
        {
            const auto& R=O->Chunks[0]->Quads[Q];
            if(R.Face>=6 || R.Cell.X<0 || R.Cell.Y<0 || R.Cell.Z<0 || R.Cell.X>=16 || R.Cell.Y>=16 || R.Cell.Z>=16) return false;
            TestTrue(TEXT("checker isolated unit face"),R.Width==1 && R.Height==1 && (R.Cell.X+R.Cell.Y+R.Cell.Z)%2==0);
            ++Seen[(R.Cell.X+16*(R.Cell.Y+16*R.Cell.Z))*6+R.Face];
        }
        for(int32 Z=0; Z<16; ++Z) for(int32 Y=0; Y<16; ++Y) for(int32 X=0; X<16; ++X) for(int32 F=0; F<6; ++F)
            TestEqual(TEXT("checker exact multiset no duplicate"),Seen[(X+16*(Y+16*Z))*6+F],(X+Y+Z)%2==0 ? 1 : 0);
        TestEqual(TEXT("checker one completion"),Total,1);
        Drain(J,*this);
        TestEqual(TEXT("published immutable quad survives drain"),O->Chunks[0]->QuadCount,12288);
        J.ReleaseRetired();
    }
    const uint64 Baseline=B->Used(EPool::Render);
    FReservation Hold;
    const uint64 Free=RenderBudgetBytes-Baseline;
    const uint64 Admission=FJob::StagingBytes()+sizeof(RuneRoomMeshJobs::FResult)+AllocationAllowance;
    if(Free<=Admission || B->Reserve(EPool::Render,Free-Admission,Hold)!=RuneRoomSparseVoxel::EResult::Ok) return false;
    {
        FJob J(B); if(!J.Begin(I,O) || !J.Dirty(FIntVector::ZeroValue,false)) return false;
        while(J.Status()==EStatus::Running) { int32 U,C; J.Pump(4096,U,C); }
        TestTrue(TEXT("checker retained actual chunk capacity refusal"),J.Status()==EStatus::Failed && J.Failure()==RuneRoomMeshJobs::EFailure::Budget);
        TestTrue(TEXT("capacity refusal keeps immutable publication"),J.Output()==O);
        TestTrue(TEXT("capacity refusal retains charges before drain"),B->Used(EPool::Render)>Baseline+Hold.GetBytes());
        Drain(J,*this);
        TestEqual(TEXT("capacity drain retains staging lifecycle charge"),B->Used(EPool::Render),Baseline+Hold.GetBytes()+FJob::StagingBytes());
        J.ReleaseRetired();
        TestEqual(TEXT("capacity explicit lifecycle rollback"),B->Used(EPool::Render),Baseline+Hold.GetBytes());
    }
    Hold.Reset(); O.Reset();
    TestEqual(TEXT("checker released all render owners"),B->Used(EPool::Render),uint64(0));
    {
        FSource Large; if(FSnapshot::Create(B,FIntVector(64,64,128),404,Large)!=RuneRoomSparseVoxel::EResult::Ok) return false;
        auto LI=Input(Large,Token); FJob J(B); if(!J.Begin(LI)) return false;
        for(int32 Z=0; Z<8; ++Z) for(int32 Y=0; Y<4; ++Y) for(int32 X=0; X<4; ++X)
            if(!J.Dirty(FIntVector(X,Y,Z),false)) return false;
        TestEqual(TEXT("starvation full FIFO admitted"),J.PendingChunks(),128);
        int32 Total=0,Guard=0;
        while(J.Status()==EStatus::Running && Guard++<300000)
        {
            int32 U,C; J.Pump(4096,U,C); Total+=C;
            TestTrue(TEXT("four completion global cap"),C>=0 && C<=PumpCompletions && PumpCompletions==4);
            TestTrue(TEXT("full FIFO positive bounded candidate work"),U>0 && U<=4096);
        }
        const int32 Capacity=int32((RenderBudgetBytes-FJob::StagingBytes()-sizeof(RuneRoomMeshJobs::FResult)-AllocationAllowance)/FChunkMesh::ChargeBytes());
        TestTrue(TEXT("full FIFO nonempty progress before capacity refusal"),Total>0);
        TestEqual(TEXT("full FIFO exact capacity prefix completions"),Total,Capacity);
        TestEqual(TEXT("full FIFO no skipped tail"),J.PendingChunks(),128-Total);
        TestTrue(TEXT("full FIFO finite refusal not starvation"),J.Status()==EStatus::Failed && J.Failure()==RuneRoomMeshJobs::EFailure::Budget);
        Drain(J,*this);
        TestEqual(TEXT("full FIFO mutable arrays charges genuinely released"),B->Used(EPool::Render),FJob::StagingBytes());
        J.ReleaseRetired(); TestEqual(TEXT("full FIFO lifecycle release"),B->Used(EPool::Render),uint64(0));
    }
    return true;
}

#endif
