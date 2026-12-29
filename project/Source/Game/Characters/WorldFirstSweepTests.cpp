#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Characters/PlayerCharacter.h"
#include "Levels/TestRoomGameMode.h"
#include "Runes/RuneParkour.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "InputKeyEventArgs.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWF2Sweep,"Game.Characters.WorldSweep",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWF2Sweep::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("WF2Sweep"));
    auto* W=Fixture.Get();
    int32 Row=0;
    for(double Origin:{22000.,10000000.})
    for(double Sign:{-1.,1.})
    for(float Dt:{1.f/120.f,1.f/60.f,1.f/30.f})
    for(float Speed:{24000.f,48000.f})
    for(int32 Kind:{0,1,2})
    {
        const FVector Start(Origin,3000.*Row++,5000.);
        auto* Pawn=W->SpawnActor<ATestRoomPlayerCharacter>(Start,FRotator::ZeroRotator);
        auto* PC=W->SpawnActor<APlayerController>();
        if(!Pawn || !PC) return false;
        PC->Possess(Pawn);
        PC->SetAsLocalPlayerController();
        auto* Move=Pawn->GetCharacterMovement();
        Move->SetMovementMode(MOVE_Falling);
        auto* Wall=W->SpawnActor<AActor>();
        auto* Box=NewObject<UBoxComponent>(Wall);
        Wall->SetRootComponent(Box);
        Box->SetMobility(EComponentMobility::Movable);
        Box->InitBoxExtent(FVector(1.,500.,500.));
        Box->SetCollisionProfileName(TEXT("BlockAll"));
        Box->SetWorldLocation(Start+FVector(Sign*150.,0.,0.));
        if(Kind) Box->RegisterComponent();
        if(Kind==2){
            Box->SetEnableGravity(false);
            Box->SetMassOverrideInKg(NAME_None,50.f,true);
            Box->SetSimulatePhysics(true);
            if(!TestTrue(TEXT("dynamic obstacle"),Box->IsSimulatingPhysics())) return false;
        }
        auto* Park=Pawn->FindComponentByClass<URuneParkour>();
        if(!Park || !Park->Dash(FVector(Sign,0,0),Speed)) return false;
        const double Begin=FPlatformTime::Seconds();
        // Keep raw step reproducible. Subdivision is a test-only comparison.
        const int32 Steps=FPlatformMisc::GetEnvironmentVariable(TEXT("TL_WF2_SUBSTEP"))==TEXT("1") && Speed*Dt>900.f ? 2 : 1;
        for(int32 I=0;I<Steps;++I)
            Move->TickComponent(Dt/Steps,LEVELTICK_All,&Move->PrimaryComponentTick);
        const double Us=(FPlatformTime::Seconds()-Begin)*1e6;
        const double D=(Pawn->GetActorLocation().X-Start.X)*Sign;
        const double Limit=149.-Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius();
        const double V=Move->Velocity.X*.01, U=Speed*.01*Sign;
        const double TargetV=Kind==2?Box->GetPhysicsLinearVelocity().X*.01:0.;
        const double M=Move->Mass;
        AddInfo(FString::Printf(TEXT("WF2_SWEEP row=%d x=%g dt=%.9g kind=%d u=%g v=%g cm=%.9g limit=%g us=%g m=%g workX=%g deltaKX=%g deltaPX=%g targetV=%g steps=%d"),
            Row,Origin,Dt,Kind,U,V,D,Limit,Us,M,.5*M*U*U,.5*M*(V*V-U*U),M*(V-U),TargetV,Steps));
        TestTrue(TEXT("finite consumed"),FMath::IsFinite(V) && FMath::IsFinite(TargetV) && Move->PendingLaunchVelocity.IsZero());
        TestTrue(TEXT("loaded vs absent"),Kind ? D>=Limit-2. && D<=Limit+.1 : FMath::Abs(D-Speed*Dt)<.1);
    }
    return true;
}
class FWF2Keys final : public IAutomationLatentCommand
{
    FAutomationTestBase* Test;
    int32 Step=0;
    uint64 LastFrame=0;
    FVector Start=FVector::ZeroVector;
    double LastZ=0., LastX=0., Deadline=0., WallX=0.;
    TWeakObjectPtr<UBoxComponent> Target;
public:
    explicit FWF2Keys(FAutomationTestBase* In):Test(In){}
    virtual bool Update() override
    {
        if(GFrameCounter<=LastFrame) return false;
        LastFrame=GFrameCounter;
        auto* View=GEngine->GameViewport.Get();
        auto* PC=View && View->GetWorld()?View->GetWorld()->GetFirstPlayerController():nullptr;
        auto* Pawn=PC?Cast<APlayerCharacter>(PC->GetPawn()):nullptr;
        if(!Test->TestTrue(TEXT("live local player"),Pawn && Pawn->IsLocallyControlled())) return true;
        auto* Move=Pawn->GetCharacterMovement();
        const auto V=Move->Velocity;
        const double X=V.Size2D();
        const auto Pos=Pawn->GetActorLocation();
        Test->AddInfo(FString::Printf(TEXT("WF2_KEY step=%d time=%.6f pos=%s v=%s"),Step,Pawn->GetWorld()->GetTimeSeconds(),*Pos.ToString(),*V.ToString()));
        auto Key=[&](FKey K,EInputEvent E){
            PC->InputKey(FInputKeyEventArgs(View->Viewport,FInputDeviceId::CreateFromInternalId(0),K,E,E==IE_Pressed?1.f:0.f,false,FPlatformTime::Cycles64()));
        };
        switch(Step++){
        case 0: Start=Pos; Key(EKeys::SpaceBar,IE_Pressed); break;
        case 1: Key(EKeys::SpaceBar,IE_Released); break;
        case 2: Test->TestTrue(TEXT("took off"),Move->IsFalling() && Pos.Z>Start.Z);
            LastZ=V.Z; Key(EKeys::SpaceBar,IE_Pressed); break;
        case 3: Key(EKeys::SpaceBar,IE_Released); break;
        case 4: Test->TestTrue(TEXT("air jump"),V.Z>LastZ);
            LastX=X; Key(EKeys::V,IE_Pressed); break;
        case 5: Key(EKeys::V,IE_Released); break;
        case 6: Test->TestTrue(TEXT("resonant acceleration"),X>LastX);
            LastX=X; Key(EKeys::LeftShift,IE_Pressed); break;
        case 7: Test->TestTrue(TEXT("first Shift only sprint"),FMath::Abs(X-LastX)<.1);
            Key(EKeys::LeftShift,IE_Released); break;
        case 8: Test->TestTrue(TEXT("release adds nothing"),FMath::Abs(X-LastX)<.1);
            Key(EKeys::RightShift,IE_Pressed); break;
        case 9: Test->TestTrue(TEXT("second Shift adds 1200"),FMath::Abs(X-LastX-1200.)<.1);
            Key(EKeys::RightShift,IE_Released); break;
        case 10: Test->TestTrue(TEXT("no repeated shift on release"),FMath::Abs(X-LastX-1200.)<.1);
            Test->TestTrue(TEXT("shift acceleration"),X>LastX && FVector::Dist2D(Start,Pos)>0.);
            {
                auto* Wall=Pawn->GetWorld()->SpawnActor<AActor>();
                if (!Wall) {Test->AddError(TEXT("wall spawn")); return true;}
                auto* Box=NewObject<UBoxComponent>(Wall);
                Target=Box;
                Wall->SetRootComponent(Box);
                Box->SetMobility(EComponentMobility::Movable);
                Box->InitBoxExtent(FVector(1.,120.,300.));
                Box->SetCollisionProfileName(TEXT("BlockAll"));
                WallX=Pos.X+240.;
                Box->SetWorldLocation(FVector(WallX,Pos.Y,Pos.Z+200.));
                Box->RegisterComponent();
                Box->SetEnableGravity(false);
                Box->SetMassOverrideInKg(NAME_None,50.f,true);
                Box->SetSimulatePhysics(true);
                Test->TestTrue(TEXT("live dynamic wall"),Box->IsSimulatingPhysics());
                Deadline=Pawn->GetWorld()->GetTimeSeconds()+.6;
            }
            break;
        default:
            if(!Target.IsValid()){Test->AddError(TEXT("missing target"));return true;}
            {
                const double Speed=Target->GetPhysicsLinearVelocity().X*.01;
                if(Speed<=0. && Pawn->GetWorld()->GetTimeSeconds()<Deadline && Step<240) break;
                const double M=Target->GetMass();
                Test->AddInfo(FString::Printf(TEXT("WF2_PUSH targetM=%g targetV=%g targetP=%g targetK=%g pawnV=%g dx=%g"),
                    M,Speed,M*Speed,.5*M*Speed*Speed,V.X*.01,WallX-Pos.X));
                Test->TestTrue(TEXT("forward response and no crossing"),Speed>0. && FMath::IsFinite(Speed) && Pos.X+Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius()<=WallX-1.+.1 && V.X<LastX+1200.);
                Target->GetOwner()->Destroy();
                return true;
            }
        }
        return false;
    }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWF2Client,"Game.Central.WorldKeys",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)
bool FWF2Client::RunTest(const FString&)
{
    ADD_LATENT_AUTOMATION_COMMAND(FWF2Keys(this));
    return true;
}
#endif
