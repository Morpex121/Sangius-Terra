#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "Materials/MaterialStateComponent.h"
#include "Playable/PlayableLabDirector.h"
#include "Runes/RuneLoadoutComponent.h"
#include "UnrealClient.h"

class FNYWaterInput final : public IAutomationLatentCommand
{
    FAutomationTestBase* T;
    int32 Phase=0;
    uint64 Frame=0;
    double Next=0.,InitialE=0.,ColdE=0.,Mass=0.;
    TWeakObjectPtr<AActor> Sample;
public:
    explicit FNYWaterInput(FAutomationTestBase* In):T(In){}
    virtual bool Update() override
    {
        if(Frame==GFrameCounter) return false;
        Frame=GFrameCounter;
        auto* View=GEngine->GameViewport.Get();
        auto* W=View?View->GetWorld():nullptr;
        auto* PC=W?W->GetFirstPlayerController():nullptr;
        if(!T->TestTrue(TEXT("game controller"),PC && PC->GetPawn() && PC->IsLocalController())) return true;
        const double Now=W->GetTimeSeconds();
        if(Now<Next) return false;
        TActorIterator<APlayableLabDirector> It(W);
        if(!It){T->AddError(TEXT("no playable director"));return true;}
        auto* Water=It->GetWaterSample();
        auto* M=Water?Water->FindComponentByClass<UMaterialStateComponent>():nullptr;
        auto* Slots=PC->GetPawn()->FindComponentByClass<URuneLoadoutComponent>();
        if(!T->TestTrue(TEXT("water and loadout"),M && Slots))return true;
        auto Key=[&](FKey K,EInputEvent E){
            View->InputKey(FInputKeyEventArgs(View->Viewport,FInputDeviceId::CreateFromInternalId(0),K,E,E==IE_Pressed?1.f:0.f,false,FPlatformTime::Cycles64()));
        };
        auto Aim=[&](){
            FVector Eye; FRotator Rotation;
            PC->GetPlayerViewPoint(Eye,Rotation);
            PC->SetControlRotation((Water->GetActorLocation()-Eye).Rotation());
        };
        const double E=M->Profile.InternalEnergy_J;
        T->AddInfo(FString::Printf(TEXT("NY_WATER step=%d t=%.6f phase=%d K=%.8g solid=%.8g E=%.12g kg=%.9g chain=%d"),
            Phase,Now,int(M->GetPhase()),M->Profile.Temperature_K,M->Profile.SolidFraction,E,M->GetMassKg(),Slots->GetPendingChain().Num()));
        if(Phase && !T->TestTrue(TEXT("same finite live sample"),Sample.Get()==Water && Mass==M->GetMassKg() &&
            FMath::IsFinite(E) && FMath::IsFinite(M->Profile.Temperature_K)))return true;
        switch(Phase++){
        case 0:
            Sample=Water; Mass=M->GetMassKg();
            InitialE=E;
            if(!T->TestTrue(TEXT("water ready before input"),Mass==1. && FMath::Abs(E-1039597.)<=1. &&
                M->Profile.SolidFraction==0.f && FMath::Abs(M->Profile.Temperature_K-293.f)<.01f))return true;
            T->AddInfo(FString::Printf(TEXT("NY_WATER initial enthalpy J=%.12g"),InitialE));
            if(!T->TestTrue(TEXT("liquid before Isa"),Mass>0. && M->GetPhase()==EMaterialPhase::Liquid))return true;
            Aim(); Next=Now+.25; break;
        case 1: Aim(); Key(EKeys::Two,IE_Pressed); break;
        case 2: Key(EKeys::Two,IE_Released); break;
        case 3: case 9:
            if(!T->TestTrue(TEXT("single queued rune"),Slots->GetPendingChain().Num()==1 &&
                Slots->GetPendingChain()[0].Id==(Phase==4?ERuneId::Isa:ERuneId::Fehu)))return true;
            Key(EKeys::Q,IE_Pressed); break;
        case 4: case 10: Key(EKeys::Q,IE_Released); Next=Now+1.;break;
        case 5:
            if(!T->TestTrue(TEXT("Isa removed energy and froze water"),E<InitialE && M->GetPhase()==EMaterialPhase::Solid && M->Profile.SolidFraction>=.9999f))return true;
            ColdE=E;
            FScreenshotRequest::RequestScreenshot(TEXT("NYFrozen.png"),true,false);
            Key(EKeys::BackSpace,IE_Pressed); break;
        case 6: Key(EKeys::BackSpace,IE_Released); Next=Now+.25; break;
        case 7: Aim(); Key(EKeys::One,IE_Pressed); break;
        case 8: Key(EKeys::One,IE_Released); break;
        case 11:
            T->TestTrue(TEXT("Fehu added energy and thawed water"),E>ColdE && M->GetPhase()==EMaterialPhase::Liquid && M->Profile.SolidFraction<=.0001f);
            FScreenshotRequest::RequestScreenshot(TEXT("NYThawed.png"),true,false);
            Next=Now+.3; break;
        default: return true;
        }
        return false;
    }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNYWaterTest,"Game.Central.WaterInput",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FNYWaterTest::RunTest(const FString&)
{
    ADD_LATENT_AUTOMATION_COMMAND(FNYWaterInput(this));
    return true;
}
#endif
