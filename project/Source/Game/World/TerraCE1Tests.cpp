#include "World/TerraWorldFrame.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "World/ZoneSaveGame.h"
#include "Materials/TerraHeatPair.h"
#include "World/TerraWakeCascade.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "HAL/IConsoleManager.h"
#include "Playable/PlayableLabDirector.h"
#include "WorldSimNative/WorldSimPersistWorker.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraCEFrame,"Game.CE1.Frame",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraCEFrame::RunTest(const FString&)
{
    FString Dir=FPaths::ProjectSavedDir()/TEXT("CE1Probe")/FGuid::NewGuid().ToString();
    ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Dir,false,true); };
    const FString Path=Dir/TEXT("frame");
    auto* Save=NewObject<UZoneSaveGame>();
    TArray<uint8> Bytes;
    if(!UGameplayStatics::SaveGameToMemory(Save,Bytes)) return false;
    auto Seal=[&](FTerraWorldFrame& F)
    {
        if(!F.Begin() || !F.PutZone(Bytes)) return false;
        for(int32 I=1;I<FTerraWorldFrame::Count;++I)
            if(!F.Put(FTerraWorldFrame::EPart(I),Save)) return false;
        return true;
    };
    FTerraWorldFrame A,B;
    if(!A.Open(Path)||!B.Open(Path)||!Seal(A)||!Seal(B)||!A.QueueCommit()) return false;
    TestTrue(TEXT("bounded"),A.Saving() && !A.Writing() && !A.Begin() && A.RefusedSaves()==1);
    TestTrue(TEXT("no early ack"),A.Revision()==0);
    if(A.PollCommit(true)!=FTerraWorldFrame::ECommit::Published) return false;
    TestFalse(TEXT("stale writer"),B.Commit());
    B.Cancel();
    if(!Seal(A)||!A.Commit()||A.Revision()!=2) return false;
    Bytes.SetNum(11);
    if(!FFileHelper::SaveArrayToFile(Bytes,*(Path+TEXT(".b"))) ||
       !FFileHelper::SaveArrayToFile(Bytes,*(Path+TEXT(".tmp")))) return false;
    for(int I=0;I<2;++I)
    {
        FTerraWorldFrame R;
        TestTrue(TEXT("repeat recovery"),R.Open(Path)&&R.Revision()==1&&R.Read(FTerraWorldFrame::Journal));
    }
    FTerraWorldFrame Bad;
    return FFileHelper::SaveArrayToFile(Bytes,*(Path+TEXT(".a"))) && !Bad.Open(Path);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraCEReceipts,"Game.CE1.Receipts",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraCEReceipts::RunTest(const FString&)
{
    using namespace WorldSimNative;
    FString Dir=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("CE1Probe")/FGuid::NewGuid().ToString());
    IFileManager::Get().MakeDirectory(*Dir,true);
    ON_SCOPE_EXIT { IFileManager::Get().DeleteDirectory(*Dir,false,true); };
    std::string Error;
    {
        FExactDedupIndex Store(TCHAR_TO_UTF8(*Dir));
        if(!Store.Open(Error)) return false;
        FPersistWorker Worker(Store,1,4096);
        for(int I=0;I<4;++I)
        {
            FDedupRecord R{I==3?"b":"a",I==2?"different":"same","receipt",I+1};
            const double Until=FPlatformTime::Seconds()+5;
            EAdmission Result;
            while((Result=Worker.Enqueue(R))==EAdmission::Busy && FPlatformTime::Seconds()<Until)
                FPlatformProcess::SleepNoStats(.001f);
            if(Result!=EAdmission::Queued) return false;
        }
        auto Stats=Worker.Shutdown();
        TestTrue(TEXT("no conflicting ACK"),Stats.Peak==1 && Stats.Published==2 && Stats.Duplicate==1 && Stats.Conflict==1 && !Stats.Failed);
    }
    FExactDedupIndex Reload(TCHAR_TO_UTF8(*Dir));
    return Reload.Open(Error) && Reload.CheckAndRecord("a","same",8,"again").Outcome==EDedupOutcome::DuplicateSamePayload &&
        Reload.CheckAndRecord("a","other",9,"again").Outcome==EDedupOutcome::Conflict;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraCEMatter,"Game.CE1.Matter",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraCEMatter::RunTest(const FString&)
{
    using namespace MaterialHeatDebitContract;
    FMaterialProfile A,B;
    A.InternalEnergy_J=1000.f;
    B.InternalEnergy_J=100.f;
    const auto Strict=EModel::CanonRejectAtomic;
    TestFalse(TEXT("second debit invalid"),TerraHeatPair::Apply(A,1,200,B,1,-200,Strict));
    TestTrue(TEXT("no partial heat"),A.InternalEnergy_J==1000 && B.InternalEnergy_J==100);
    FRefusalRecord Rec{};
    FReservation R;
    const FTxnKey Key{0xCE100FULL,1,1};
    ResetAtomicLedger();
    ON_SCOPE_EXIT { ResetAtomicLedger(); };
    auto Prepare=[&](float Q,uint64 Revision)
    {
        return ReservePairAtomic(A.InternalEnergy_J,-Q,B.InternalEnergy_J,Q,Strict,Rec,Key,R,Revision,true);
    };
    if(Prepare(250,4)!=ECommitStatus::StaleRevision || Prepare(250,0)!=ECommitStatus::Pending ||
       !AbortReserved(Key) || Prepare(250,0)!=ECommitStatus::Pending) return false;
    if(!TerraHeatPair::Apply(A,1,-250,B,1,250,Strict) ||
        !EffectMatchesEnergy(A.InternalEnergy_J,R,false) || !EffectMatchesEnergy(B.InternalEnergy_J,R,true) ||
        !FinalizeApplied(Key)) return false;
    TestTrue(TEXT("same receipt"),Prepare(250,0)==ECommitStatus::Duplicate);
    TestTrue(TEXT("other amount"),Prepare(125,0)==ECommitStatus::Conflict);
    TestTrue(TEXT("closed pair joules"),A.InternalEnergy_J==750 && B.InternalEnergy_J==350);
    A.OxidationLevel=.5f;
    A.MagicalConductivity=8.f;
    A.ElectricalConductivity=8.f;
    TestTrue(TEXT("separate default conductivities"),A.GetMagicalConductivity()==6.f && A.GetEffectiveConductivity()==4.f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraCECascade,"Game.CE1.FairWake",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraCECascade::RunTest(const FString&)
{
    constexpr int32 N=50000;
    for(const bool Fair:{false,true})
    {
        TerraActivity::FCascade Graph(16,123,Fair);
        Graph.Resize(N);
        for(int32 I=1;I<N;++I)
        {
            Graph.Connect(0,I);
            Graph.Connect(I,I% (N-1)+1);
        }
        if(Graph.Request(0,1,122)) return false;
        Graph.Request(0,1,123);
        Graph.Drain(1);
        if(Fair && Graph.Stats().FairEdges!=16) return false;
        for(int I=0;I<200000;++I) Graph.Request(0,2,123);
        int32 Steps=0;
        while(Graph.Backlog() && Steps++<N)
        {
            if(Graph.Backlog()>N) return false;
            Graph.Drain(32);
        }
        const auto& S=Graph.Stats();
        if(Graph.Backlog() || S.Unique!=N || S.DuplicateMasks<199999 || S.PeakReady>16 ||
            (Fair && (!S.Resumes || S.MaxWaitPops>=N))) return false;
        for(int32 I=0;I<N;++I) if(Graph.Mask(I)!=3) return false;
        UE_LOG(LogTemp,Display,TEXT("CE1_FAIR fifo=%d vertices=%d served=%llu resumes=%llu wait=%llu"),
            Fair,N,S.Served,S.Resumes,S.MaxWaitPops);
        Graph.Resize(3);
        if(Graph.Backlog() || Graph.Mask(0) || Graph.Stats().Requests) return false;
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraCEControls,"Game.Central.CE1Controls",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FTerraCEControls::RunTest(const FString&)
{
    if(!FPaths::ProjectSavedDir().Contains(TEXT("WorldProbe-")) ||
       !FParse::Param(FCommandLine::Get(),TEXT("TerraAsyncSave"))) return false;
    struct FInputRun
    {
        double Start=FPlatformTime::Seconds();
        double Frozen=0.;
        uint64 LastFrame=0;
        int Step=0;
        TWeakObjectPtr<UWorld> Original;
    };
    auto Run=MakeShared<FInputRun>();
    ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this,Run]()
    {
        if(FPlatformTime::Seconds()-Run->Start>120.)
        { AddError(FString::Printf(TEXT("lab input timeout step %d"),Run->Step));return true; }
        if(GFrameCounter<Run->LastFrame+3) return false;
        auto* View=GEngine->GameViewport.Get();
        auto* W=View?View->GetWorld():nullptr;
        if(!W || !W->HasBegunPlay()) return false;
        auto* F=FTerraWorldFrame::Get(W);
        auto* PC=W->GetFirstPlayerController();
        if(!F || !F->CanSimulate() || !PC || !PC->GetPawn()) return false;
        TActorIterator<APlayableLabDirector> Lab(W);
        if(!Lab) return false;
        auto Key=[&](FKey K)
        {
            for(auto E:{IE_Pressed,IE_Released})
                PC->InputKey(FInputKeyEventArgs(View->Viewport,FInputDeviceId::CreateFromInternalId(0),K,E,
                    E==IE_Pressed?1.f:0.f,false,FPlatformTime::Cycles64()));
        };
        auto Mode=[](const TCHAR* Name)
        {
            auto* C=IConsoleManager::Get().FindConsoleVariable(Name);
            return C?C->GetInt():-2;
        };
        switch(Run->Step)
        {
        case 0:
            if(!TestTrue(TEXT("fresh slot"),F->Revision()==0)) return true;
            Run->Original=W;
            Key(EKeys::PageUp); break;
        case 1:
            TestTrue(TEXT("diagnostics panel"),Lab->GetTelemetryText().Contains(TEXT("SimLoad")));
            Key(EKeys::NumPadOne);break;
        case 2:
            TestEqual(TEXT("ARS switched"),Mode(TEXT("Terra.ARS.CellCollect")),0);
            Key(EKeys::NumPadTwo);break;
        case 3:
            TestEqual(TEXT("debt switched"),Mode(TEXT("Terra.Water.DebtBudget")),0);
            Key(EKeys::Pause);break;
        case 4:
            if(!TestTrue(TEXT("paused"),UGameplayStatics::IsGamePaused(W))) return true;
            Run->Frozen=W->GetTimeSeconds();break;
        case 5:
            TestTrue(TEXT("no world advance"),Run->Frozen==W->GetTimeSeconds());
            Key(EKeys::PageDown);break;
        case 6:
            TestTrue(TEXT("step and pause"),W->GetTimeSeconds()>Run->Frozen && UGameplayStatics::IsGamePaused(W));
            Key(EKeys::Pause);break;
        case 7:
            if(!TestFalse(TEXT("running"),UGameplayStatics::IsGamePaused(W))) return true;
            Key(EKeys::F5);break;
        case 8:
            if(F->Saving()) return false;
            if(!TestTrue(TEXT("published"),F->Revision()==1)) return true;
            Key(EKeys::Insert);break;
        case 9:
            if(!TestTrue(TEXT("confirm required"),Run->Original.Get()==W)) return true;
            Key(EKeys::Insert);break;
        default:
            if(Run->Original.Get()==W) return false;
            TestTrue(TEXT("new map restores generation"),F->Revision()==1 && F->bReadyForSave);
            return true;
        }
        Run->LastFrame=GFrameCounter;
        ++Run->Step;
        return false;
    }));
    return true;
}
#endif
