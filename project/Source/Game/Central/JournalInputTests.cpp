#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Playable/PlayableLabDirector.h"
#include "Playable/PlayableLabJournalSave.h"

class FNYJournalInput final : public IAutomationLatentCommand
{
    FAutomationTestBase* T;
    int32 Phase=0;
    uint64 Frame=0;
    TWeakObjectPtr<AActor> Copper;
public:
    explicit FNYJournalInput(FAutomationTestBase* In):T(In){}
    virtual bool Update() override
    {
        if(Frame==GFrameCounter) return false;
        Frame=GFrameCounter;
        auto* View=GEngine->GameViewport.Get();
        auto* W=View?View->GetWorld():nullptr;
        auto* PC=W?W->GetFirstPlayerController():nullptr;
        if(!T->TestTrue(TEXT("game controller"),PC && PC->IsLocalController())) return true;
        TActorIterator<APlayableLabDirector> It(W);
        if(!It){T->AddError(TEXT("no playable director"));return true;}
        auto* Director=*It;
        auto Key=[&](FKey K,EInputEvent E){
            PC->InputKey(FInputKeyEventArgs(View->Viewport,FInputDeviceId::CreateFromInternalId(0),K,E,E==IE_Pressed?1.f:0.f,false,FPlatformTime::Cycles64()));
        };
        switch(Phase++){
        case 0:{
            FString Dir;
            TArray<FString> Saves;
            IFileManager::Get().FindFilesRecursive(Saves,*FPaths::ProjectSavedDir(),TEXT("*.sav"),true,false);
            if(!T->TestTrue(TEXT("dedicated empty test profile"),
                FParse::Param(FCommandLine::Get(),TEXT("TerraTestJournal")) &&
                FParse::Value(FCommandLine::Get(),TEXT("UserDir="),Dir) && !Dir.IsEmpty() &&
                FPaths::IsUnderDirectory(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()),FPaths::ConvertRelativePathToFull(Dir)) &&
                Saves.IsEmpty() && !UGameplayStatics::DoesSaveGameExist(UPlayableLabJournalSave::SlotName(),0)))return true;
            Copper=Director->GetCopperSample();
            if(!T->TestTrue(TEXT("three live samples"),Copper.IsValid() && Director->GetWaterSample() && Director->GetLogSample()))return true;
            Key(EKeys::F5,IE_Pressed);break;
        }
        case 1:Key(EKeys::F5,IE_Released);break;
        case 2:{
            auto* Save=Cast<UPlayableLabJournalSave>(UGameplayStatics::LoadGameFromSlot(UPlayableLabJournalSave::SlotName(),0));
            if(!T->TestTrue(TEXT("journal written"),Save && Save->SchemaVersion==1 && Save->CompletedSteps.Contains(9)))return true;
            T->AddInfo(Director->GetFeedbackText());
            Key(EKeys::F6,IE_Pressed);break;
        }
        case 3:Key(EKeys::F6,IE_Released);break;
        default:
            T->TestTrue(TEXT("journal reloaded, same copper"),Director->IsObjectiveDone(9) && Copper.IsValid() &&
                Copper.Get()==Director->GetCopperSample() && Director->GetJournalText().Contains(TEXT("HISTORY reloaded")));
            T->AddInfo(Director->GetFeedbackText());
            return true;
        }
        return false;
    }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNYJournalTest,"Game.Central.JournalInput",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FNYJournalTest::RunTest(const FString&)
{
    ADD_LATENT_AUTOMATION_COMMAND(FNYJournalInput(this));
    return true;
}
#endif
