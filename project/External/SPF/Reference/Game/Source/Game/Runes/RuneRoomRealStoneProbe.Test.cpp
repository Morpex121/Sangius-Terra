#include "Misc/AutomationTest.h"
#include "RuneRoomOccupiedContact.h"
#include "RuneRoomContact.h"
#include "RuneRoomStaticSupport.h"
#include "RuneRoomContactStep.h"
#include "RunePhysicsTestItem.h"
#include "RunePhysicsTestRoom.h"
#include "Engine/World.h"
#include "RuneRoomSourcePreparation.h"
#include "RuneRoomGeneratedLifecycle.h"
#include "HAL/PlatformTime.h"
#include "UObject/StrongObjectPtr.h"
#include "Misc/FileHelper.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTLS.h"
#include "HAL/IConsoleManager.h"
#include "Engine/AssetManager.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace RuneRoomSourcePreparation
{
struct FPreparationG1Access
{
    static bool Start(FPreparation& P, const RuneRoomVoxelSource::FMeshInput& Mesh, FString& Error)
    {
        P.EffectiveSettings.Dimensions=FIntVector(8,8,8);
        P.EffectiveSettings.CellSize=FVector3f(.25f);
        return P.StartCertification(Mesh,Error);
    }
    static RuneRoomVoxelSource::FNativeObjectGuard& Guard(FPreparation& P) { return P.LifetimeGuard; }
    static bool Valid(const FPreparation& P) { return P.HasValidLifetime(); }
    static void Arm(FPreparation& P) { P.Status=EState::Copying; P.PreparationWork=7; }
    static int64 Work(const FPreparation& P) { return P.PreparationWork; }
    static bool RawStart(FPreparation& P, const RuneRoomVoxelSource::FMeshInput& Mesh, FString& Error)
    { return P.StartCertification(Mesh,Error); }
    static uint64 JobBytes(const FPreparation& P) { return P.JobGuard.Bytes(); }
    static RuneRoomVoxelSource::FSourceJob* Job(FPreparation& P) { return P.Job.Get(); }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomDiagnosticNativeGuards,
    "Game.Runes.Physics.FullRoom.DiagnosticNativeGuardsG1",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomDiagnosticNativeGuards::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    using namespace RuneRoomSourcePreparation;
    constexpr uint64 Competing=4096;
    const uint64 PrepN=sizeof(FPreparation)+AllocationAllowance, JobN=sizeof(FSourceJob)+AllocationAllowance;
    // Actual Item factory seam, including a nonzero shared baseline. Render descriptor debit is separate.
    for (int32 Delta : {-1,0})
    {
        auto Budget=MakeShared<FBudget>(Competing+PrepN+Delta);
        FReservation Baseline; TestTrue(TEXT("competing reservation"),Budget->Reserve(EPool::Voxel,Competing,Baseline)==RuneRoomSparseVoxel::EResult::Ok);
        FNativeLifetimeEvidence Evidence; FNativeLifetimeScope Scope(Evidence);
        TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game,false));
        if (!World.IsValid()) { AddError(TEXT("guard test world allocation")); return false; }
        auto* Item=World->SpawnActor<ARunePhysicsTestItem>();
        if (!Item) { World->DestroyWorld(false); return false; }
        Item->Material=EMaterialType::Wood; Item->VisualMesh=FSoftObjectPath(); Item->SurfaceMaterial=FSoftObjectPath();
        FString Error; const bool Began=Item->BeginRoomSource(Budget,Error);
        TestEqual(TEXT("actual Item exactN/N-1 creation"),Began,Delta==0);
        TestEqual(TEXT("constructor skipped on native reserve denial"),Evidence.Count,uint32(Delta==0?2:0));
        if (Began)
        {
            TestTrue(TEXT("real charged Item Preparation"),Item->SourcePreparation.IsValid());
            TestEqual(TEXT("exact final Preparation ABI guard"),Item->SourcePreparation->NativeGuardBytes(),PrepN);
            Item->CancelRoomSource(); Item->CancelRoomSource();
            TestFalse(TEXT("inactive empty holder reset"),Item->SourcePreparation.IsValid());
            TestEqual(TEXT("reserve precedes constructor"),Evidence.Records[0].Event,ENativeLifetimeEvent::Reserve);
            TestEqual(TEXT("actual constructor event"),Evidence.Records[1].Event,ENativeLifetimeEvent::ConstructPreparation);
            TestEqual(TEXT("destructor then heap deletion then guard release"),Evidence.Count,uint32(5));
            TestEqual(TEXT("destructor"),Evidence.Records[2].Event,ENativeLifetimeEvent::DestroyPreparation);
            TestEqual(TEXT("operator delete returned"),Evidence.Records[3].Event,ENativeLifetimeEvent::DeletePreparation);
            TestEqual(TEXT("guard release last"),Evidence.Records[4].Event,ENativeLifetimeEvent::Release);
        }
        TestEqual(TEXT("actual Item exact shared baseline"),Budget->Used(EPool::Voxel),Competing);
        TestEqual(TEXT("render descriptor restored"),Budget->Used(EPool::Render),uint64(0));
        World->DestroyWorld(false);
    }
    // Actual Preparation -> Job creation seam. N allows construction (later topology may refuse);
    // N-1 MUST skip construction. These are distinct oracles, not a promise of workspace success.
    FMeshInput Mesh; Mesh.Units=TEXT("m");
    Mesh.Vertices={{{0,0,0}},{{1,0,0}},{{0,1,0}},{{0,0,1}}};
    Mesh.Triangles={{0,2,1,0},{0,1,3,0},{1,2,3,0},{2,0,3,0}};
    for (int32 Delta : {-1,0})
    {
        auto Budget=MakeShared<FBudget>(Competing+PrepN+JobN+Delta); FReservation Baseline;
        Budget->Reserve(EPool::Voxel,Competing,Baseline);
        auto Preparation=FPreparation::CreateGuarded(Budget);
        if (!Preparation) { AddError(TEXT("outer native guard fixture")); return false; }
        FNativeLifetimeEvidence Evidence; FNativeLifetimeScope Scope(Evidence);
        FString Error; FPreparationG1Access::Start(*Preparation,Mesh,Error);
        uint32 Constructors=0;
        for(uint32 I=0;I<Evidence.Count;++I) if(Evidence.Records[I].Event==ENativeLifetimeEvent::ConstructJob) ++Constructors;
        TestEqual(TEXT("real Job N/N-1 constructor count"),Constructors,uint32(Delta==0));
        if (Delta==0)
        {
            TestEqual(TEXT("Job reserve before constructor"),Evidence.Records[0].Event,ENativeLifetimeEvent::Reserve);
            TestEqual(TEXT("Job constructor"),Evidence.Records[1].Event,ENativeLifetimeEvent::ConstructJob);
            TestEqual(TEXT("Job destructor"),Evidence.Records[2].Event,ENativeLifetimeEvent::DestroyJob);
            TestEqual(TEXT("Job deallocation"),Evidence.Records[3].Event,ENativeLifetimeEvent::DeleteJob);
            TestEqual(TEXT("Job guard release after deallocation"),Evidence.Records[4].Event,ENativeLifetimeEvent::Release);
        }
        TestEqual(TEXT("failed inner Begin leaves outer live/charged"),Budget->Used(EPool::Voxel),Competing+PrepN);
        FPreparation::DestroyGuarded(Preparation);
        TestEqual(TEXT("nested exact baseline"),Budget->Used(EPool::Voxel),Competing);
    }
    UE_LOG(LogTemp,Display,TEXT("G1_NATIVE_GUARDS job=%llu prep=%llu allowance=%llu competitor=%llu itemBytes=%llu"),JobN,PrepN,uint64(AllocationAllowance),Competing,uint64(sizeof(ARunePhysicsTestItem)));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomNativeGuardAdmissionMatrix,
    "Game.Runes.Physics.FullRoom.NativeGuardAdmissionMatrixM02",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomNativeGuardAdmissionMatrix::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    const TCHAR* Names[]={TEXT("empty"),TEXT("undersized"),TEXT("moved"),TEXT("reset"),TEXT("wrong-budget"),TEXT("bound")};
    for (int32 Case=0; Case<6; ++Case)
    {
        AddInfo(Names[Case]);
        auto Budget=MakeShared<FBudget>(); auto OtherBudget=MakeShared<FBudget>();
        FNativeObjectGuard Guard, Moved;
        if (Case!=0) { TestTrue(TEXT("fixture reserve"),Guard.Reserve(Case==4?OtherBudget:Budget,sizeof(FSourceJob)-(Case==1?1:0))); }
        if (Case==2) { Moved=MoveTemp(Guard); }
        if (Case==3) { Guard.Reset(); }
        if (Case==5) { TestTrue(TEXT("fixture bind"),Guard.Bind(&Case,sizeof(FSourceJob))); }
        const uint64 Before=Budget->Used(EPool::Voxel);
        FNativeLifetimeEvidence Evidence; FNativeLifetimeScope Scope(Evidence);
        auto Denied=FSourceJob::CreateGuarded(Budget,Guard);
        TestFalse(TEXT("admission denied"),Denied.IsValid());
        uint32 Constructors=0;
        for (uint32 I=0; I<Evidence.Count; ++I)
        { if (Evidence.Records[I].Event==ENativeLifetimeEvent::ConstructJob) { ++Constructors; } }
        TestEqual(TEXT("zero constructor entries"),Constructors,uint32(0));
        TestEqual(TEXT("no reservation mutation"),Budget->Used(EPool::Voxel),Before);
    }
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomNativeGuardLiveInvalidation,
    "Game.Runes.Physics.FullRoom.NativeGuardLiveInvalidationM02",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomNativeGuardLiveInvalidation::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    FVoxelSettings Settings; Settings.Dimensions=FIntVector(8,8,8); Settings.CellSize=FVector3f(.25f);
    TArray<FInitialCell> Cells; FInitialCell Cell;
    Cell.Coordinate=FIntVector::ZeroValue; Cell.Value.bOccupied=true; Cells.Add(Cell);
    for (int32 Case=0; Case<4; ++Case)
    {
        auto Budget=MakeShared<FBudget>(); FNativeObjectGuard Guard, Moved;
        if (!Guard.Reserve(Budget,sizeof(FSourceJob))) { return false; }
        auto Job=FSourceJob::CreateGuarded(Budget,Guard);
        if (!TestTrue(TEXT("ample guarded admission"),Job.IsValid())) { return false; }
        TestTrue(TEXT("guarded classified happy path"),Job->BeginClassified(Budget,Settings,1,Cells).Error==EError::None);
        TestTrue(TEXT("guarded Pump happy path"),Job->Pump(1).Error==EError::None);
        const EStage Stage=Job->State(); const FWorkCounters Counters=Job->Counters();
        if (Case==0 || Case==3) { Guard.Reset(); }
        if (Case==1) { Moved=MoveTemp(Guard); Guard=MoveTemp(Moved); }
        if (Case==2)
        {
            FNativeObjectGuard Replacement; Replacement.Reserve(Budget,sizeof(FSourceJob));
            Guard=MoveTemp(Replacement); Guard.Bind(Job.Get(),sizeof(FSourceJob));
        }
        if (Case==3) { Guard.Reserve(Budget,sizeof(FSourceJob)); Guard.Bind(Job.Get(),sizeof(FSourceJob)); }
        const uint64 Before=Budget->Used(EPool::Voxel);
        TestFalse(TEXT("invalidated admission cannot revive"),Job->HasNativeGuard(Budget));
        TestTrue(TEXT("Pump rejected"),Job->Pump(1).Error==EError::Budget);
        TestTrue(TEXT("classified restart rejected"),Job->BeginClassified(Budget,Settings,1,Cells).Error==EError::Budget);
        FMeshInput Mesh; FSourceJob* Owner=Job.Get();
        TestTrue(TEXT("mesh restart rejected"),Job->Begin(Budget,Mesh,Settings,0,Owner).Error==EError::Budget);
        TestNull(TEXT("no published owner"),Owner);
        TestFalse(TEXT("no snapshot publication"),Job->Snapshot().IsValid());
        TestEqual(TEXT("unchanged stage"),Job->State(),Stage);
        TestEqual(TEXT("unchanged total work"),Job->Counters().TotalUnits,Counters.TotalUnits);
        TestEqual(TEXT("unchanged pump work"),Job->Counters().PumpUnits,Counters.PumpUnits);
        TestEqual(TEXT("no entry reservations"),Budget->Used(EPool::Voxel),Before);
        Job.Reset(); Guard.Reset();
    }
    auto Budget=MakeShared<FBudget>(); FSourceJob Legacy;
    TestTrue(TEXT("separate legacy classified path"),Legacy.BeginClassified(Budget,Settings,1,Cells).Error==EError::None);
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomPreparationGuardInvalidation,
    "Game.Runes.Physics.FullRoom.PreparationGuardInvalidationM02",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomPreparationGuardInvalidation::RunTest(const FString&)
{
    using namespace RuneRoomVoxelSource; using namespace RuneRoomSparseVoxel;
    using namespace RuneRoomSourcePreparation;
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game,false));
    if (!World.IsValid()) { return false; }
    auto* Item=World->SpawnActor<ARunePhysicsTestItem>();
    if (!Item) { World->DestroyWorld(false); return false; }
    for (int32 Case=0; Case<6; ++Case)
    {
        auto Budget=MakeShared<FBudget>(); auto OtherBudget=MakeShared<FBudget>();
        auto P=FPreparation::CreateGuarded(Budget);
        if (!P) { World->DestroyWorld(false); return false; }
        TestTrue(TEXT("ample guarded Preparation binding"),FPreparationG1Access::Valid(*P));
        FPreparationG1Access::Arm(*P);
        auto& Guard=FPreparationG1Access::Guard(*P); FNativeObjectGuard Moved;
        if (Case==2) { Moved=MoveTemp(Guard); }
        else
        {
            Guard.Reset();
            if (Case==1) { Guard.Reserve(Budget,sizeof(FPreparation)-1); }
            if (Case==4) { Guard.Reserve(OtherBudget,sizeof(FPreparation)); Guard.Bind(P.Get(),sizeof(FPreparation)); }
            if (Case==5) { Guard.Reserve(Budget,sizeof(FPreparation)); Guard.Bind(P.Get(),sizeof(FPreparation)); }
        }
        const uint64 Before=Budget->Used(EPool::Voxel); FString Error; int32 Used=99;
        FNativeLifetimeEvidence Evidence; FNativeLifetimeScope Scope(Evidence);
        TestFalse(TEXT("guarded Preparation invalid"),FPreparationG1Access::Valid(*P));
        TestFalse(TEXT("Begin refuses before Cancel"),P->Begin(nullptr,FTransform3f::Identity,TEXT("guard-negative"),EMaterialType::Wood,1,Error));
        RuneRoomSourceAdapter::FGeneratedDescriptor Descriptor;
        TestFalse(TEXT("generated refuses before Item read"),P->BeginGeneratedRoom(*Item,Descriptor,FTransform3f::Identity,EMaterialType::Wood,Error));
        FMeshInput Mesh;
        TestFalse(TEXT("certification refuses before reserve"),FPreparationG1Access::RawStart(*P,Mesh,Error));
        TestFalse(TEXT("Pump refuses before work"),P->Pump(1,Used,Error));
        TestEqual(TEXT("zero pump units"),Used,0);
        TestEqual(TEXT("state preserved"),P->State(),RuneRoomSourcePreparation::EState::Copying);
        TestEqual(TEXT("work preserved"),FPreparationG1Access::Work(*P),int64(7));
        TestFalse(TEXT("no owner publication"),P->Published().IsValid());
        TestNull(TEXT("no Job publication"),FPreparationG1Access::Job(*P));
        TestEqual(TEXT("no entry budget mutation"),Budget->Used(EPool::Voxel),Before);
        TestEqual(TEXT("no reserve or constructor events"),Evidence.Count,uint32(0));
        FPreparation::DestroyGuarded(P);
    }
    auto Budget=MakeShared<FBudget>(); FPreparation Legacy(Budget);
    TestTrue(TEXT("explicit legacy Preparation permitted"),FPreparationG1Access::Valid(Legacy));
    FMeshInput HappyMesh; HappyMesh.Units=TEXT("m");
    HappyMesh.Vertices={{{0,0,0}},{{1,0,0}},{{0,1,0}},{{0,0,1}}};
    HappyMesh.Triangles={{0,2,1,0},{0,1,3,0},{1,2,3,0},{2,0,3,0}};
    FString HappyError;
    TestTrue(TEXT("separate legacy certification entry"),FPreparationG1Access::Start(Legacy,HappyMesh,HappyError));
    Legacy.Cancel();
    auto Happy=FPreparation::CreateGuarded(Budget);
    if (!Happy) { World->DestroyWorld(false); return false; }
    TestTrue(TEXT("ample guarded certification entry"),FPreparationG1Access::Start(*Happy,HappyMesh,HappyError));
    TestEqual(TEXT("guarded certification state"),Happy->State(),RuneRoomSourcePreparation::EState::Certifying);
    FPreparation::DestroyGuarded(Happy);
    World->DestroyWorld(false);
    return true;
}
namespace RuneRoomVoxelSource
{
struct FDiagnosticFrozenRunFixture
{
    static bool Load(uint64 Generation, FIntersectionDiagnosticRequest& Request, FString& Output,
        FString& Refusal)
    {
        Refusal.Reset();
        const auto Refuse=[&Refusal](const TCHAR* Code)->bool { Refusal=Code; return false; };
        FString Path, Text;
        if (!FParse::Param(FCommandLine::Get(),TEXT("I08FreezeHarness")))
        { return Refuse(TEXT("I08_FREEZE_SWITCH_MISSING")); }
        if (!FParse::Value(FCommandLine::Get(),TEXT("I08Manifest="),Path))
        { return Refuse(TEXT("I08_MANIFEST_SWITCH_MISSING")); }
        if (!FParse::Value(FCommandLine::Get(),TEXT("I08Output="),Output))
        { return Refuse(TEXT("I08_OUTPUT_SWITCH_MISSING")); }
        if (!FFileHelper::LoadFileToString(Text,*Path))
        { Refusal=FString::Printf(TEXT("I08_MANIFEST_READ_FAILED path=%s"),*Path); return false; }
        TArray<FString> Lines; Text.ParseIntoArrayLines(Lines,false);
        if (Lines.Num()<6) { return Refuse(TEXT("I08_MANIFEST_LINES_MISSING")); }
        if (Lines[0]!=TEXT("I08-local-freeze-v1"))
        { return Refuse(TEXT("I08_FREEZE_IDENTITY_MISMATCH")); }
        if (Lines[1]!=TEXT("shared1-diagnostic-export-v3"))
        { return Refuse(TEXT("I08_SCHEMA_IDENTITY_MISMATCH")); }
        uint8 Digests[3][32] = {};
        for (int32 D=0; D<3; ++D)
        {
            if (Lines[D+2].Len()!=64)
            { Refusal=FString::Printf(TEXT("I08_DIGEST_LENGTH digest=%d length=%d"),D,Lines[D+2].Len()); return false; }
            for (int32 B=0; B<32; ++B)
            {
                const TCHAR A=Lines[D+2][B*2], C=Lines[D+2][B*2+1];
                const auto Hex=[](TCHAR V)->int32 { return V>='0' && V<='9'?V-'0':V>='a' && V<='f'?V-'a'+10:-1; };
                if (Hex(A)<0 || Hex(C)<0)
                { Refusal=FString::Printf(TEXT("I08_DIGEST_HEX digest=%d byte=%d"),D,B); return false; }
                Digests[D][B]=uint8(Hex(A)*16+Hex(C));
            }
        }
        // Compare the literal suffix, including its final LF. Rejoining parsed lines with
        // cull-empty=false adds an LF for the terminal empty record of the runner's text.
        int32 MappingStart=0;
        for (int32 I=0; I<5; ++I)
        {
            const int32 Newline=Text.Find(TEXT("\n"),ESearchCase::CaseSensitive,ESearchDir::FromStart,MappingStart);
            if (Newline==INDEX_NONE) { return Refuse(TEXT("I08_MANIFEST_SEPARATOR_MISSING")); }
            MappingStart=Newline+1;
        }
        const FString Mapping=Text.Mid(MappingStart);
        const FString CompiledMapping=FSourceJob::FrozenRunEnumMappingForTest();
        if (Mapping!=CompiledMapping)
        {
            int32 FirstDifference=0;
            while (FirstDifference<Mapping.Len() && FirstDifference<CompiledMapping.Len() &&
                Mapping[FirstDifference]==CompiledMapping[FirstDifference]) { ++FirstDifference; }
            Refusal=FString::Printf(TEXT("I08_ENUM_MAPPING_MISMATCH offset=%d manifestLength=%d compiledLength=%d"),
                FirstDifference,Mapping.Len(),CompiledMapping.Len());
            return false;
        }
        Request={}; Request.Generation=Generation; Request.Ledger=EDiagnosticLedger::Wrapper;
        Request.Binding=FIntersectionDiagnosticBinding(0x3258443148525352ull,3,
            FIntersectionDiagnosticHandle::WireBytes,Digests[1],Digests[2],Digests[1]);
        const EDiagnosticBindingStatus BindingStatus=Request.Binding.Status();
        if (BindingStatus!=EDiagnosticBindingStatus::SuppliedUnverified)
        {
            Refusal=FString::Printf(TEXT("I08_BINDING_REFUSED status=%u reason=%s"),uint32(BindingStatus),
                FIntersectionDiagnosticBinding::StatusReason(BindingStatus));
            return false;
        }
        Request.Binding.bFrozenFixtureValidated=true;
        Request.Binding.FrozenFixtureThread=FPlatformTLS::GetCurrentThreadId();
        return true;
    }
};
}
namespace
{
class FRealStoneProbeCommand final : public IAutomationLatentCommand
{
public:
    explicit FRealStoneProbeCommand(FAutomationTestBase& InTest, bool InFrozen=false, int32 InFirst=0, int32 InCount=5,
        double InObservationSeconds=300.0)
        : Test(InTest), FirstIndex(FMath::Clamp(InFirst,0,4)), VariantCount(FMath::Clamp(InCount,1,5)),
          ObservationSeconds(FMath::Clamp(InObservationSeconds,0.25,300.0)), bFrozen(InFrozen)
    { Index=FirstIndex; }

    bool Update() override
    {
        if (!World.IsValid())
        {
            World.Reset(UWorld::CreateWorld(EWorldType::Game, false));
            if (!World.IsValid())
            {
                Test.AddError(TEXT("REALSTONE world allocation failed"));
                return true;
            }
            Room = World->SpawnActor<ARunePhysicsTestRoom>();
            if (!Room)
            {
                Test.AddError(TEXT("REALSTONE room allocation failed"));
                FinishWorld();
                return true;
            }
            Budget = MakeShared<RuneRoomSparseVoxel::FBudget>();
            Room->SourceBudget = Budget;
            const FString Id = FString::Printf(TEXT("stone-%02d"), Index + 1);
            Item = Room->CreateItem(Id, EMaterialType::Stone, .024, .6, FVector::ZeroVector);
            if (!Item || !Room->StoneMeshes.IsValidIndex(Index) || !Room->StoneMaterials.IsValidIndex(Index))
            {
                Test.AddError(TEXT("REALSTONE configured item allocation failed"));
                FinishWorld();
                return true;
            }
            Item->VisualVariant = Index;
            Item->VisualMesh = Room->StoneMeshes[Index];
            Item->SurfaceMaterial = Room->StoneMaterials[Index];
            Item->InteriorMaterial = FSoftObjectPath(TEXT("/Game/SangiusTerra/Materials/M_Stone"));
            Started = FPlatformTime::Seconds();
            FString Error;
            RuneRoomVoxelSource::FIntersectionDiagnosticRequest Request;
            FString FreezeRefusal;
            if (bFrozen && !RuneRoomVoxelSource::FDiagnosticFrozenRunFixture::Load(uint64(Index+1),Request,Output,FreezeRefusal))
            {
                Test.AddError(FString::Printf(TEXT("I08 frozen fixture validation refused: %s"),*FreezeRefusal));
                FinishWorld(); return true;
            }
            const bool Began = Item->BeginRoomSource(Budget.ToSharedRef(), Error,bFrozen?&Request:nullptr);
            Test.AddInfo(FString::Printf(TEXT("REALSTONE begin id=%s mesh=%s material=%s result=%d error=%s"),
                *Id, *Item->VisualMesh.ToString(), *Item->SurfaceMaterial.ToString(), Began, *Error));
            if (!Began)
            {
                Complete(false, Error);
                return Index >= FirstIndex + VariantCount;
            }
        }
        for (int32 Slice = 0; Slice < 32; ++Slice)
        {
            const uint8 BeforeStage = Item->RoomPrepStage;
            const FString Before = Item->SourcePreparation ? Item->SourcePreparation->ProgressDiagnostic() : TEXT("preparation=none");
            int32 Used = 0;
            FString Error;
            const bool Pumped = Item->PumpRoomSource(RuneRoomVoxelSource::PumpUnits, Used, Error);
            Work += Used;
            ++Pumps;
            const FString After = Item->SourcePreparation ? Item->SourcePreparation->ProgressDiagnostic() : TEXT("preparation=none");
            if (BeforeStage != Item->RoomPrepStage || !Pumped || Pumps == 1 || Pumps % 1024 == 0)
            {
                Test.AddInfo(FString::Printf(TEXT("REALSTONE pump id=%s result=%d used=%d total=%lld calls=%lld stage-before=%d stage-after=%d before={%s} after={%s} error=%s"),
                    *Item->StableId, Pumped, Used, Work, Pumps, BeforeStage, Item->RoomPrepStage, *Before, *After, *Error));
            }
            if (!Pumped || Item->IsRoomSourceReady())
            {
                Complete(Pumped && Item->IsRoomSourceReady(), Error);
                return Index >= FirstIndex + VariantCount;
            }
            if (FPlatformTime::Seconds() - Started > ObservationSeconds ||
                Work > int64(FMath::CeilToDouble(ObservationSeconds * RuneRoomVoxelSource::MaxTriangleTests)))
            {
                Complete(false, FString::Printf(TEXT("%.3f-second diagnostic observation ceiling; production limit unchanged"), ObservationSeconds));
                return Index >= FirstIndex + VariantCount;
            }
            if (BeforeStage == 0 && Item->RoomPrepStage == 0)
            {
                break;
            }
        }
        return Index >= FirstIndex + VariantCount;
    }

private:
    void Complete(bool Ready, const FString& Error)
    {
        const auto Certificate = Item->CertifiedSource;
        Test.AddInfo(FString::Printf(TEXT("REALSTONE terminal id=%s ready=%d certificate=%d pending=%d work=%lld calls=%lld seconds=%.6f diagnostic={%s} error=%s"),
            *Item->StableId, Ready, Certificate.IsValid(), Item->HasRoomSourcePending(), Work, Pumps,
            FPlatformTime::Seconds() - Started,
            Item->SourcePreparation ? *Item->SourcePreparation->ProgressDiagnostic() : TEXT("preparation=none"), *Error));
        Test.AddInfo(FString::Printf(TEXT("REALSTONE identity id=%s issued-for-room-item=%d current-mass=%d source-transform=%s observation-incomplete=%d"),
            *Item->StableId, Certificate && Certificate->IsIssuedFor(*Room, *Item),
            Certificate && Certificate->HasCurrentMassProperties(), *Item->PendingSourceTransform.ToHumanReadableString(),
            Error.Contains(TEXT("probe observation ceiling"))));
        if (Ready && Certificate)
        {
            const auto& Mass = Certificate->GetMassProperties();
            const auto& Lattice = Certificate->GetLatticeCm();
            const auto& Accuracy = Certificate->GetAccuracy();
            Test.AddInfo(FString::Printf(TEXT("REALSTONE lattice id=%s origin-cm=%s cell-cm=%s version=%u salt=%llu default-material=%u max-preparation=%lld weld-m=%.17g min-area-m4=%.17g min-shell-m3=%.17g probe-chain=%d"),
                *Item->StableId, *Lattice.Origin.ToString(), *Lattice.CellSize.ToString(), Lattice.Version,
                Lattice.SettingsSalt, uint32(Lattice.DefaultMaterial), Lattice.MaxPreparationUnits,
                Lattice.WeldToleranceMeters, Lattice.MinimumAreaSquaredMeters4, Lattice.MinimumShellVolumeMeters3,
                Lattice.MaxProbeChain));
            Test.AddInfo(FString::Printf(TEXT("REALSTONE metrics id=%s dimensions=%s occupied=%lld chunks=%d mass=%.17g volume=%.17g com=%s inertia=(%.17g,%.17g,%.17g,%.17g,%.17g,%.17g) accuracy=%d volume-error=%.17g com-error=%.17g"),
                *Item->StableId, *Lattice.Dimensions.ToString(), Certificate->GetSupport().OccupiedCells,
                Certificate->GetSnapshot()->AllocatedChunks(), Mass.MassKg, Mass.VolumeM3,
                *Mass.COMLocalM.ToString(), Mass.BodyInertia.XX, Mass.BodyInertia.YY, Mass.BodyInertia.ZZ,
                Mass.BodyInertia.XY, Mass.BodyInertia.XZ, Mass.BodyInertia.YZ, Accuracy.bVerified,
                Accuracy.RelativeVolumeError, Accuracy.CenterDiscrepancyMeters));
        }
        else
        {
            Test.AddInfo(FString::Printf(TEXT("REALSTONE metrics id=%s certified-metrics=unavailable topology=see-public-progress-diagnostic"), *Item->StableId));
        }
        if (bFrozen)
        {
            Item->CancelRoomSource();
            RuneRoomVoxelSource::FIntersectionDiagnosticHandle Handle;
            const bool Taken=Item->TakeIntersectionDiagnostic(Handle);
            TArray<uint8> Bytes; Bytes.SetNumUninitialized(RuneRoomVoxelSource::FIntersectionDiagnosticHandle::WireBytes);
            uint32 Written=0;
            auto Status=RuneRoomVoxelSource::EIntersectionDiagnosticStatus::NoArtifact;
            while (Taken && Written<uint32(Bytes.Num()))
            {
                uint32 Chunk=0;
                Status=Handle.Drain(Bytes.GetData()+Written,FMath::Min(uint32(4096),uint32(Bytes.Num())-Written),Chunk);
                Written+=Chunk;
                if (!Chunk || (Status!=RuneRoomVoxelSource::EIntersectionDiagnosticStatus::Detached &&
                    Status!=RuneRoomVoxelSource::EIntersectionDiagnosticStatus::Done)) { break; }
            }
            const FString Path=FPaths::Combine(Output,FString::Printf(TEXT("stone-%02d.wire"),Index+1));
            const bool Saved=Taken && Status==RuneRoomVoxelSource::EIntersectionDiagnosticStatus::Done &&
                Written==uint32(Bytes.Num()) && FFileHelper::SaveArrayToFile(Bytes,*Path);
            Test.TestTrue(TEXT("I08 sealed owned wire export"),Saved);
            Test.AddInfo(FString::Printf(TEXT("I08 export id=%s taken=%d bytes=%u status=%u path=%s geometry-ready=%d"),
                *Item->StableId,Taken,Written,uint32(Status),*Path,Ready));
        }
        else { Test.TestTrue(*FString::Printf(TEXT("%s public certified readiness: %s"), *Item->StableId, *Error), Ready); }
        FinishWorld();
        ++Index;
        Work = 0;
        Pumps = 0;
    }

    void FinishWorld()
    {
        if (Item) Item->CancelRoomSource();
        Item = nullptr;
        Room = nullptr;
        if (World.IsValid()) World->DestroyWorld(false);
        World.Reset();
        Budget.Reset();
    }

    FAutomationTestBase& Test;
    TStrongObjectPtr<UWorld> World;
    ARunePhysicsTestRoom* Room = nullptr;
    ARunePhysicsTestItem* Item = nullptr;
    TSharedPtr<RuneRoomSparseVoxel::FBudget> Budget;
    int32 Index = 0;
    int32 FirstIndex = 0;
    int32 VariantCount = 5;
    int64 Work = 0;
    int64 Pumps = 0;
    double Started = 0;
    double ObservationSeconds = 8.0;
    bool bFrozen = false;
    FString Output;
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomRealStoneProbe,
    "Game.Runes.Physics.FullRoom.RealStonePublicPreparationProbe",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomRealStoneProbe::RunTest(const FString& Parameters)
{
    int32 Variant = 0;
    if (FParse::Value(*Parameters,TEXT("Variant="),Variant) && (Variant < 0 || Variant > 4))
    {
        AddError(TEXT("REALSTONE entrypoint requires Variant=0..4; no probe was started"));
        return false;
    }
    double ObservationSeconds = 300.0;
    if (FParse::Value(*Parameters,TEXT("Seconds="),ObservationSeconds) &&
        (!FMath::IsFinite(ObservationSeconds) || ObservationSeconds < 0.25 || ObservationSeconds > 300.0))
    {
        AddError(TEXT("REALSTONE entrypoint requires Seconds in [0.25,300.0]; no probe was started"));
        return false;
    }
    AddInfo(FString::Printf(TEXT("REALSTONE_ENTRYPOINT_READY variant=%d seconds=%.3f"), Variant, ObservationSeconds));
    ADD_LATENT_AUTOMATION_COMMAND(FRealStoneProbeCommand(*this,false,Variant,1,ObservationSeconds));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomFrozenStoneProbe,
    "Game.Runes.Physics.FullRoom.FrozenStoneDiagnosticI08",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomFrozenStoneProbe::RunTest(const FString&)
{
    ADD_LATENT_AUTOMATION_COMMAND(FRealStoneProbeCommand(*this,true));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneRoomP4BoundaryAuthoritySlice,
    "Game.Runes.Physics.FullRoom.BoundaryAuthoritySlice",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneRoomP4BoundaryAuthoritySlice::RunTest(const FString&)
{
    AddInfo(TEXT("P4_BOUNDARY_SLICE_BEGIN"));
    IConsoleVariable* RockProbe=IConsoleManager::Get().FindConsoleVariable(TEXT("r.PhysicsRoom.RockProbe"));
    if(!RockProbe) { AddError(TEXT("RockProbe console variable unavailable")); return false; }
    const int32 Previous=RockProbe->GetInt(); RockProbe->Set(1,ECVF_SetByCode);
    TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game,false));
    ARunePhysicsTestRoom* Room=World.IsValid()?World->SpawnActor<ARunePhysicsTestRoom>():nullptr;
    bool Result=false;
    if(!Room) AddError(TEXT("isolated world or room allocation failed"));
    else
    {
        const FSoftObjectPath RockMeshPath(TEXT("/Game/Rock_Collection_04/Meshes/Rock_01/StaticMeshes/SM_Rock_01"));
        TSharedPtr<FStreamableHandle> RockMeshLoadHandle =
            UAssetManager::GetStreamableManager().RequestAsyncLoad(RockMeshPath,FStreamableDelegate());
        if(!RockMeshLoadHandle)
        {
            AddError(TEXT("P4 Rock_01 mesh async load request failed"));
            Room=nullptr;
            if(World.IsValid()) World->DestroyWorld(false);
            RockProbe->Set(Previous,ECVF_SetByCode);
            return false;
        }
        FlushAsyncLoading();
        Room->DispatchBeginPlay();
        auto& Lifecycle = RuneRoomGeneratedLifecycle::Bank();
        for (int32 Turn=0; Turn<256 && Lifecycle.ClockStopped(); ++Turn) Lifecycle.Advance();
        if (Lifecycle.ClockStopped())
        {
            AddError(FString::Printf(TEXT("P4 lifecycle bootstrap remained stopped state=%d occupied=%d"),
                int32(Lifecycle.State()), Lifecycle.Occupied()));
        }
        const int32 Cap=32768;
        for(int32 Tick=0;Tick<Cap && !Room->P4TestSourcesReady();++Tick) Room->Tick(float(RuneRoomSI::Step));
        ARunePhysicsTestItem* Rock=Room->P4TestRock();
        const bool OneRock=Room->P4TestItemCount()==1 && Rock!=nullptr;
        const bool SourceReady=Rock && Rock->IsRoomSourceReady();
        AddInfo(FString::Printf(TEXT("P4_SOURCE_CERTIFIED one-rock=%d room-source-ready=%d bSourcesReady=%d"),OneRock,SourceReady,Room->P4TestSourcesReady()));
        for(int32 Tick=0;Tick<Cap && !(Room->P4TestBoundaryAttempted() && Room->P4TestPublishedBoundary());++Tick) Room->Tick(float(RuneRoomSI::Step));
        const bool Attempted=Room->P4TestBoundaryAttempted();
        const bool OwnerSlot=Room->P4TestOwnerSlotValid();
        const bool Published=Room->P4TestPublishedBoundary();
        const bool Bound=Rock && Room->P4TestBoundaryBoundTo(*Rock);
        AddInfo(FString::Printf(TEXT("P4_BOUNDARY_READY attempted=%d owner-slot=%d published=%d bound-rock=%d job={%s}"),Attempted,OwnerSlot,Published,Bound,*Room->P4TestBoundaryDiagnostic()));
        if(Rock && !Published)
        {
            RuneRoomSourcePreparation::FCurrentState CurrentState;
            const TCHAR* FrameFailure=TEXT("None");
            const bool ReadCurrent=Rock->ReadCurrentRoomSourceState(CurrentState,&FrameFailure);
            AddInfo(FString::Printf(TEXT("P4_SOURCE_FRAME readable=%d detail=%s"),ReadCurrent,ReadCurrent?TEXT("None"):FrameFailure));
        }
        Room->P4TestResetAuthorityRecheck();
        Room->Step(RuneRoomSI::Step);
        const bool Authority=Room->P4TestAuthorityRecheckRan() && Room->P4TestAuthorityAccepted() && Room->P4TestAuthorityFailure()==TEXT("None");
        AddInfo(FString::Printf(TEXT("P4_AUTHORITY_RECHECK ran=%d accepted=%d failure=%s"),Room->P4TestAuthorityRecheckRan(),Room->P4TestAuthorityAccepted(),*Room->P4TestAuthorityFailure()));
        AddInfo(FString::Printf(TEXT("P4_BOUNDARY_SLICE_TERMINAL one-rock=%d source-ready=%d sources-ready=%d attempted=%d owner-slot=%d published=%d bound-rock=%d authority=%d failure=%s"),OneRock,SourceReady,Room->P4TestSourcesReady(),Attempted,OwnerSlot,Published,Bound,Authority,*Room->P4TestAuthorityFailure()));
        if(!OneRock) AddError(TEXT("predicate failed: exactly one Rock stone-01 required"));
        if(!SourceReady || !Room->P4TestSourcesReady()) AddError(TEXT("predicate failed: source readiness"));
        if(!Attempted) AddError(TEXT("predicate failed: boundary was not attempted"));
        if(!OwnerSlot || !Published || !Bound) AddError(TEXT("predicate failed: retained published boundary is not bound to stone-01"));
        if(!Authority) AddError(TEXT("predicate failed: authority recheck was not accepted with failure None"));
        if(const auto* Geometry=Room->P4TestBoundary())
        {
            RuneRoomRigidBody::FState Pose;
            Pose.COMWorldM=Geometry->Mass().COMLocalM;
            RuneRoomContact::FPlane Planes[6];
            const FVector3d Size=Geometry->Lattice().CellSizeMeters();
            for(int32 P=0;P<6;++P)
            {
                const int32 Axis=P/2;
                const double Normal=P%2?-1:1;
                Planes[P].Inward=FVector3d::ZeroVector;
                Planes[P].Inward[Axis]=Normal;
                const int32 K=Normal>0?Geometry->OccupiedMinimumCorner()[Axis]:Geometry->OccupiedMaximumCorner()[Axis];
                Planes[P].Offset=Normal*(Geometry->Lattice().OriginMeters()[Axis]+double(K)*Size[Axis]);
            }
            RuneRoomOccupiedContact::FWorkBudget Work;
            RuneRoomOccupiedContact::FShellSeparation Separation;
            RuneRoomOccupiedContact::EFailure Failure;
            const bool Classified=Geometry->ClassifyNonpenetratingShell(Pose,Planes,Work,Separation,Failure);
            AddInfo(FString::Printf(TEXT("P2_REAL_STONE_AXIS classified=%d work=%llu failure=%d"),Classified,Work.Consumed(),int32(Failure)));
            TestTrue(TEXT("P2 real occupied stone exact extrema classification"),Classified);
            if(Classified)
            {
                RuneRoomContactStep::FInput EventInput;
                EventInput.Boundary=Geometry; EventInput.Initial=Pose;
                for(int32 P=0;P<6;++P) { EventInput.Planes[P]=Planes[P]; }
                RuneRoomContactStep::FSettings EventSettings;
                EventSettings.H=RuneRoomSI::Step;
                EventSettings.GravityMs2=FVector3d(0,0,-RuneRoomSI::Gravity);
                RuneRoomContactStep::FEventBracket Event;
                RuneRoomContactStep::EFailure EventFailure;
                RuneRoomOccupiedContact::FWorkBudget EventWork;
                uint64 IntegrationUsed=0;
                const bool EventReady=RuneRoomContactStep::FindFirstEvent(EventInput,EventSettings,EventWork,IntegrationUsed,Event,EventFailure);
                TestTrue(TEXT("P3 touching event evidence"),EventReady);
                if(EventReady)
                {
                    TestTrue(TEXT("P3 evidence consumes no time"),Event.LowerSeconds==0 && Event.UpperSeconds==0 && !Event.bCommitAuthority);
                    for(int32 A=0;A<3;++A)
                    { TestTrue(TEXT("P3 event initial COM enclosed"),Event.Motion.COMWorldM.Lower[A]<=Pose.COMWorldM[A] && Event.Motion.COMWorldM.Upper[A]>=Pose.COMWorldM[A]); }
                }
                for(int32 P=0;P<6;++P)
                { TestTrue(TEXT("P2 exact occupied extrema touch"),Separation.Planes[P].Status==RuneRoomOccupiedContact::EGapStatus::Touching); }
                for(int32 P=0;P<6;++P) { EventInput.Planes[P].Offset-=1; }
                RuneRoomOccupiedContact::FWorkBudget FreeWork;
                uint64 FreeUsed=0;
                RuneRoomContactStep::FResult Free;
                RuneRoomContactStep::EFailure FreeFailure;
                const bool FreeReady=RuneRoomContactStep::StageStep(EventInput,EventSettings,FreeWork,FreeUsed,Free,FreeFailure);
                TestTrue(TEXT("P3 real stone full separated step"),FreeReady);
                if(FreeReady)
                { TestTrue(TEXT("P3 separated step consumed full time and audited"),Free.bFullStep && Free.bEnergyAudited && Free.AdvancedSeconds==EventSettings.H && !Free.bCommitAuthority); }
                for(int32 P=0;P<6;++P) { EventInput.Planes[P]=Planes[P]; EventInput.Planes[P].Offset-=.001; }
                EventInput.Initial.VelocityMs=FVector3d(0,0,-1);
                RuneRoomOccupiedContact::FWorkBudget FlightWork;
                IntegrationUsed=0;
                const bool FlightReady=RuneRoomContactStep::FindFirstEvent(EventInput,EventSettings,FlightWork,IntegrationUsed,Event,EventFailure);
                TestTrue(TEXT("P3 first flight event bracket"),FlightReady);
                if(FlightReady)
                {
                    TestTrue(TEXT("P3 event is interval not touching pose"),Event.Status==RuneRoomContactStep::EEventStatus::EventBracket && Event.UpperSeconds>Event.LowerSeconds && !Event.bCommitAuthority);
                    const double Times[]={Event.LowerSeconds,(Event.LowerSeconds+Event.UpperSeconds)*.5,Event.UpperSeconds};
                    for(double Time:Times)
                    for(int32 A=0;A<3;++A)
                    {
                        const double X=Pose.COMWorldM[A]+(EventInput.Initial.VelocityMs[A]*Time+EventSettings.GravityMs2[A]*((.5*Time)*Time));
                        const double V=EventInput.Initial.VelocityMs[A]+EventSettings.GravityMs2[A]*Time;
                        TestTrue(TEXT("P3 event trajectory sample enclosed"),Event.Motion.COMWorldM.Lower[A]<=X && Event.Motion.COMWorldM.Upper[A]>=X);
                        TestTrue(TEXT("P3 event velocity sample enclosed"),Event.Motion.VelocityMs.Lower[A]<=V && Event.Motion.VelocityMs.Upper[A]>=V);
                    }
                }
                RuneRoomSparseVoxel::FReservation QueryCharge;
                const uint64 QueryBytes=RuneRoomOccupiedContact::ShellScratchBytes+
                    sizeof(RuneRoomOccupiedContact::FShellPatchBlock)*RuneRoomOccupiedContact::MaxShellBlocks+
                    2*RuneRoomSparseVoxel::AllocationAllowance;
                const bool Reserved=Room->SourceBudget->Reserve(RuneRoomSparseVoxel::EPool::Voxel,QueryBytes,QueryCharge)==RuneRoomSparseVoxel::EResult::Ok;
                TestTrue(TEXT("P2 full contact scratch admitted"),Reserved);
                if(Reserved)
                {
                    auto Scratch=MakeUnique<RuneRoomOccupiedContact::FShellQueryScratch>();
                    auto Blocks=MakeUnique<RuneRoomOccupiedContact::FShellPatchBlock[]>(RuneRoomOccupiedContact::MaxShellBlocks);
                    RuneRoomOccupiedContact::FShellPatchBuffer Buffer;
                    Buffer.Blocks=Blocks.Get(); Buffer.Capacity=RuneRoomOccupiedContact::MaxShellBlocks;
                    RuneRoomOccupiedContact::FWorkBudget ContactWork;
                    const bool Contacts=Geometry->QueryNonpenetratingShell(Pose,Planes,*Scratch,Buffer,ContactWork,Failure);
                    AddInfo(FString::Printf(TEXT("P2_FULL_CONTACT contacts=%d blocks=%d points=%d work=%llu failure=%d"),Contacts,Buffer.Count,Buffer.PointCount,ContactWork.Consumed(),int32(Failure)));
                    TestTrue(TEXT("P2 complete real stone axis contacts fit"),Contacts);
                    if(Contacts)
                    {
                        RuneRoomContact::FPlane SupportPlanes[6];
                        for(int32 P=0;P<6;++P)
                        { SupportPlanes[P]=Planes[P]; if(P!=4) { SupportPlanes[P].Offset-=1; } }
                        RuneRoomStaticSupport::FSettings SupportSettings;
                        RuneRoomStaticSupport::FResult Support;
                        RuneRoomStaticSupport::EFailure SupportFailure;
                        RuneRoomOccupiedContact::FWorkBudget SupportWork;
                        const bool Supported=RuneRoomStaticSupport::Stage(*Geometry,Geometry->Mass(),Pose,SupportPlanes,
                            SupportSettings,*Scratch,Blocks.Get(),RuneRoomOccupiedContact::MaxShellBlocks,SupportWork,Support,SupportFailure);
                        AddInfo(FString::Printf(TEXT("P2_REAL_SUPPORT supported=%d patches=%d work=%llu failure=%d"),Supported,Support.Work.Patches,SupportWork.Consumed(),int32(SupportFailure)));
                        TestTrue(TEXT("P2 real stone support resolves or explicitly rejects unbalanced loads"),
                            Supported || SupportFailure==RuneRoomStaticSupport::EFailure::Loads);
                        const int32 SavedCount=Buffer.Count, SavedPoints=Buffer.PointCount;
                        const auto SavedFeature=Buffer.Blocks[0].Feature;
                        RuneRoomOccupiedContact::FWorkBudget Denied;
                        Denied.Consume(RuneRoomOccupiedContact::GeometryWorkLimit-1);
                        TestFalse(TEXT("P2 failed query preserves complete prior result"),Geometry->QueryNonpenetratingShell(Pose,Planes,*Scratch,Buffer,Denied,Failure));
                        TestEqual(TEXT("P2 failed query retains block count"),Buffer.Count,SavedCount);
                        TestEqual(TEXT("P2 failed query retains point count"),Buffer.PointCount,SavedPoints);
                        TestTrue(TEXT("P2 failed query retains first feature"),Buffer.Blocks[0].Feature.Minimum==SavedFeature.Minimum && Buffer.Blocks[0].Feature.Maximum==SavedFeature.Maximum);
                    }
                }
                RuneRoomOccupiedContact::FWorkBudget Exhausted;
                Exhausted.Consume(RuneRoomOccupiedContact::GeometryWorkLimit-66559);
                auto Sentinel=Separation;
                TestFalse(TEXT("P2 budget exhaustion refuses"),Geometry->ClassifyNonpenetratingShell(Pose,Planes,Exhausted,Sentinel,Failure));
                TestTrue(TEXT("P2 budget failure typed"),Failure==RuneRoomOccupiedContact::EFailure::WorkLimit);
                TestEqual(TEXT("P2 failure retains output charge"),Sentinel.ReservedWork,Separation.ReservedWork);
            }
        }
        RunePhysicsSceneIdentity::FSourceAuthority SceneAuthority;
        FString SceneError;
        const bool SceneReady=Rock && Room->ResolveSceneSource(*Rock,SceneAuthority,SceneError);
        TestTrue(FString::Printf(TEXT("P1 production scene source resolves: %s"),*SceneError),SceneReady);
        if(SceneReady)
        {
            const double OriginalFriction=Rock->Profile.Friction;
            Rock->Profile.Friction+=.001;
            RunePhysicsSceneIdentity::FSourceAuthority Sentinel=SceneAuthority;
            TestFalse(TEXT("P1 production material mutation rejects"),Room->ResolveSceneSource(*Rock,Sentinel,SceneError));
            TestTrue(TEXT("P1 failure preserves authority output"),Sentinel.Handle==SceneAuthority.Handle);
            Rock->Profile.Friction=OriginalFriction;
            TestTrue(TEXT("P1 restored exact source resolves"),Room->ResolveSceneSource(*Rock,Sentinel,SceneError));
        }
        if(SceneReady)
        {
            const double Friction=Rock->Profile.Friction;
            Rock->Profile.Friction+=.001;
            Room->P3TestQueueTimeDebt(RuneRoomSI::Step);
            TestFalse(TEXT("P3 refused source step reports failure"),Room->Step(RuneRoomSI::Step));
            Room->Tick(0);
            TestEqual(TEXT("P3 refused tick retains full time debt"),Room->P3TestTimeDebt(),RuneRoomSI::Step);
            Rock->Profile.Friction=Friction;
        }
        Result=OneRock && SourceReady && Room->P4TestSourcesReady() && Attempted && OwnerSlot && Published && Bound && Authority && SceneReady;
    }
    Room=nullptr;
    if(World.IsValid()) World->DestroyWorld(false);
    RockProbe->Set(Previous,ECVF_SetByCode);
    return Result;
}
#endif
