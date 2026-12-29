#include "Central/SupportLossStand.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Kismet/GameplayStatics.h"
#include "Playable/PlayableLabMapGate.h"

class FTerraSupportInputSequence final : public IAutomationLatentCommand
{
    FAutomationTestBase* T;
    uint64 Frame=0;
    int32 Phase=0, Pass=0;
    double Release=0.;
    const double Start=FPlatformTime::Seconds();
    TWeakObjectPtr<UWorld> Prior;
    TWeakObjectPtr<ASupportLossStand> PreviousStand;
public:
    explicit FTerraSupportInputSequence(FAutomationTestBase* In):T(In){}
    virtual bool Update() override
    {
        if(FPlatformTime::Seconds()-Start>90.) {T->AddError(TEXT("support timeout"));return true;}
        if(GFrameCounter==Frame) return false;
        Frame=GFrameCounter;
        auto* View=GEngine->GameViewport.Get();
        auto* W=View?View->GetWorld():nullptr;
        if(!W || W==Prior.Get() || !W->HasBegunPlay() || !PlayableLabMapGate::IsTerraLabMap(W->GetMapName())) return false;
        auto* PC=W->GetFirstPlayerController();
        if(!PC || !PC->GetPawn()) return false;
        ASupportLossStand* Stand=nullptr;
        for(TActorIterator<ASupportLossStand> It(W);It;++It){
            if(Stand){T->AddError(TEXT("duplicate stand"));return true;}
            Stand=*It;
        }
        auto Key=[&](FKey K,EInputEvent E){
            PC->InputKey(FInputKeyEventArgs(View->Viewport,FInputDeviceId::CreateFromInternalId(0),K,E,E==IE_Pressed?1.f:0.f,false,FPlatformTime::Cycles64()));
        };
        if(!Phase){
            if(Pass && !T->TestFalse(TEXT("old stand retired"),PreviousStand.IsValid()))return true;
            if(!T->TestNull(TEXT("no stale state"),Stand)) return true;
            PC->ConsoleCommand(TEXT("TL.Support Show"),true);
            Phase=1;
            return false;
        }
        if(Phase==8){
            T->TestNull(TEXT("explicit close removed stand"),Stand);
            return true;
        }
        if(!T->TestNotNull(TEXT("stand visible to world"),Stand))return true;
        const auto& B=Stand->Read();
        auto Near=[](double A,double V){return FMath::Abs(A-V)<1.e-8;};
        switch(Phase){
        case 1:
            if(B.time<.25) return false;
            T->TestTrue(TEXT("two-pin equilibrium"),Near(B.reaction,98.1)&&Near(B.guide,0.)&&Near(B.z,1.05));
            Key(EKeys::F7,IE_Pressed); break;
        case 2: Key(EKeys::F7,IE_Released); break;
        case 3:
            T->TestTrue(TEXT("single pin reaction"),!B.supports[0].attached && B.supports[1].attached && Near(B.reaction,196.2)&&Near(B.guide,-147.15)&&Near(B.z,1.05));
            Release=B.time;
            Key(EKeys::F8,IE_Pressed); break;
        case 4: Key(EKeys::F8,IE_Released); break;
        case 5:
            if(!B.grounded && B.time-Release<1.) return false;
            T->AddInfo(FString::Printf(TEXT("SMS_RUN pass=%d flight=%.12g impulse=%.12g loss=%.12g"),Pass,B.hit-Release,B.impactJ,B.dissipated));
            T->TestTrue(TEXT("physical contact"),B.grounded && Near(B.hit-Release,FMath::Sqrt(2./9.81)) &&
                Near(B.impactJ,20.*FMath::Sqrt(19.62)) && Near(B.dissipated,196.2) && Near(B.z,.05) && Near(B.v,0.));
            Key(EKeys::F9,IE_Pressed); break;
        case 6: Key(EKeys::F9,IE_Released); break;
        case 7:
            T->TestTrue(TEXT("reset"),B.supports[0].attached && B.supports[1].attached && B.hit<0. && B.impactJ==0. && B.dissipated==0. && Near(B.z,1.05));
            if(++Pass==2){
                PC->ConsoleCommand(TEXT("TL.Support Close"),true);
                Phase=8;
                return false;
            }
            // Leave a loaded stand in the first world for map teardown.
            PreviousStand=Stand;
            Prior=W;
            UGameplayStatics::OpenLevel(W,FName(TEXT("/Game/SangiusTerra/L_TerraLab")));
            Phase=0;
            return false;
        }
        ++Phase;
        return false;
    }
};

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraSupportInputTest,"Game.Central.SupportInput",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FTerraSupportInputTest::RunTest(const FString&)
{
    ADD_LATENT_AUTOMATION_COMMAND(FTerraSupportInputSequence(this));
    return true;
}
#endif
