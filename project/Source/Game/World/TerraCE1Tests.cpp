#include "World/TerraWorldFrame.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "World/ZoneSaveGame.h"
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
#endif
