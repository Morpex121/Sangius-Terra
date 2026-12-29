#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Characters/PlayerCharacter.h"
#include "Levels/TestRoomGameMode.h"
#include "Runes/RunePhysicsTypes.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneParkour.h"
#include "Creature/CreatureFightTestFixtures.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWorldFirstMotion,"Game.Characters.WorldFirstMotion",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FWorldFirstMotion::RunTest(const FString&)
{
    CreatureFightFixture::FWorld Fixture(TEXT("WorldFirstMotion"));
    auto* W=Fixture.Get();
    const FVector Origin(22000.,0.,5000.);
    APlayerCharacter* Pawn=W->SpawnActor<ATestRoomPlayerCharacter>(Origin,FRotator::ZeroRotator);
    auto* PC=W->SpawnActor<APlayerController>();
    if (!TestTrue(TEXT("player and controller"),PC && Pawn)) return false;
    PC->Possess(Pawn);
    PC->SetControlRotation(FRotator::ZeroRotator);
    auto* Move=Pawn->GetCharacterMovement();
    auto* R=Pawn->FindComponentByClass<UResonanceComponent>();
    auto* Park=Pawn->FindComponentByClass<URuneParkour>();
    if(!TestTrue(TEXT("player components"),Move && R && Park)) return false;
    Move->SetMovementMode(MOVE_Falling);
    // Drive exactly one component step independently of world tick registration.
    Move->SetComponentTickEnabled(false);
    auto Trace=[&](const TCHAR* Phase,float Dt){
        AddInfo(FString::Printf(TEXT("WF2 %s dt=%g begun=%d possess=%d role=%d local=%d valid=%d skip=%d capsule=%d mode=%d reg=%d pos=%s v=%s pending=%s"),
            Phase,Dt,Pawn->HasActorBegunPlay(),Pawn->GetController()==PC,int(Pawn->GetLocalRole()),Pawn->IsLocallyControlled(),
            Move->HasValidData(),Move->ShouldSkipUpdate(Dt),Move->UpdatedComponent==Pawn->GetCapsuleComponent(),int(Move->MovementMode),
            Move->PrimaryComponentTick.IsTickFunctionRegistered(),*Pawn->GetActorLocation().ToString(),*Move->Velocity.ToString(),*Move->PendingLaunchVelocity.ToString()));
    };
    auto Tick=[&](float Dt){
        Trace(TEXT("before_step"),Dt);
        ++GFrameCounter;
        Move->TickComponent(Dt,LEVELTICK_All,&Move->PrimaryComponentTick);
        W->Tick(LEVELTICK_All,Dt);
        Trace(TEXT("after_step"),Dt);
        TestTrue(TEXT("movement consumed launch"),Move->PendingLaunchVelocity.IsZero());
    };
    Move->Velocity=FVector(1200,0,0);
    Trace(TEXT("before_counter"),1.f/60.f);
    TestTrue(TEXT("counter dash"),Park->Dash(-FVector::ForwardVector,1200.f));
    TestTrue(TEXT("exact cancellation"),Move->Velocity.IsZero() && Move->PendingLaunchVelocity.IsZero());
    TestTrue(TEXT("restart"),Park->Dash(FVector::ForwardVector,1200.f));
    Trace(TEXT("after_restart"),1.f/60.f);
    Move->TickComponent(1.f/60.f,LEVELTICK_All,&Move->PrimaryComponentTick);
    Trace(TEXT("nonlocal_control"),1.f/60.f);
    TestTrue(TEXT("no local player skips controlled move"),!Pawn->IsLocallyControlled() && Move->HasValidData() && !Move->ShouldSkipUpdate(1.f/60.f) && Pawn->GetActorLocation().Equals(Origin,0.01));
    PC->SetAsLocalPlayerController();
    TestTrue(TEXT("local controller"),Pawn->IsLocallyControlled());
    TestTrue(TEXT("restart from rest"),Move->PendingLaunchVelocity.Equals(FVector(1200,0,0),0.01));
    Tick(1.f/60.f);
    TestTrue(TEXT("single application"),FMath::Abs(Pawn->GetActorLocation().X-Origin.X-20.)<0.1);
    Tick(1.f/120.f);
    TestTrue(TEXT("coast without replay"),FMath::Abs(Pawn->GetActorLocation().X-Origin.X-30.)<0.1 && FMath::Abs(Move->Velocity.X-1200.)<0.1);
    for(float Level:{10.f,100.f,400.f})
    {
        R->DebugSetStateForTesting(Level,0.f);
        Move->Velocity=FVector(100.,50.,75.);
        const auto Prior=Move->Velocity;
        Pawn->HandleDashInput();
        const auto First=Move->PendingLaunchVelocity;
        TestTrue(TEXT("V adds scaled velocity"),First.Equals(Prior+FVector(RunePhysicsTuning::VDashDistanceUU(Level),0,0),0.1));
        const float Next=R->GetAvailableChannel();
        TestTrue(TEXT("resonance grows"),Next>Level);
        Pawn->HandleDashInput();
        TestTrue(TEXT("same step V accumulates"),Move->PendingLaunchVelocity.Equals(First+FVector(RunePhysicsTuning::VDashDistanceUU(Next),0,0),0.1));
        const auto BeforeShift=Move->PendingLaunchVelocity;
        Pawn->HandleShiftInput();
        Pawn->HandleRightShiftInput();
        Pawn->HandleShiftReleased();
        TestTrue(TEXT("overlap still sprinting"),Move->MaxWalkSpeed==Pawn->SprintSpeed);
        Pawn->HandleRightShiftReleased();
        TestTrue(TEXT("release both"),Move->MaxWalkSpeed==Pawn->BaseWalkSpeed);
        TestTrue(TEXT("held shift is not double tap"),Move->PendingLaunchVelocity==BeforeShift);
        Pawn->HandleShiftInput();
        Pawn->HandleShiftReleased();
        TestTrue(TEXT("fixed increment"),Move->PendingLaunchVelocity.Equals(BeforeShift+FVector(1200.,0.,0.),0.1));
        AddInfo(FString::Printf(TEXT("MOTION R=%.3f V=%.6f Shift=%.6f"),Level,First.X-Prior.X,Move->PendingLaunchVelocity.X-BeforeShift.X));
        Tick(1.f/60.f);
        TestTrue(TEXT("actual travel"),Move->Velocity.X>Prior.X && Move->IsFalling());
    }
    Pawn->HandleShiftInput();
    Pawn->HandleShiftReleased();
    for(int32 I=0;I<21;++I) Tick(1.f/60.f);
    Pawn->HandleShiftInput();
    Pawn->HandleShiftReleased();
    TestTrue(TEXT("slow taps only sprint"),Move->PendingLaunchVelocity.IsZero());
    for(int32 I=0;I<16;++I)
    {
        const auto Before=Move->Velocity;
        Pawn->JumpStarted();
        Pawn->JumpEnded();
        TestTrue(TEXT("jump adds vertical impulse"),Move->PendingLaunchVelocity.Equals(Before+FVector(0,0,600),0.1));
        Tick(1.f/60.f);
        if (!TestTrue(TEXT("sustained flight"),Move->IsFalling() && Move->Velocity.Z>Before.Z)) return false;
    }
    auto* Wall=W->SpawnActor<AActor>();
    auto* Box=NewObject<UBoxComponent>(Wall);
    Wall->SetRootComponent(Box);
    const auto Start=Pawn->GetActorLocation();
    Box->InitBoxExtent(FVector(1.,2000.,2000.));
    Box->SetCollisionProfileName(TEXT("BlockAll"));
    Box->SetWorldLocation(Start+FVector(350.,0.,0.));
    Box->RegisterComponent();
    for(int32 I=0;I<20;++I)
        if (!TestTrue(TEXT("successive dashes"),Park->Dash(FVector::ForwardVector,1200.f))) return false;
    const auto Launch=Move->PendingLaunchVelocity;
    const auto Radius=Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius();
    Tick(1.f/30.f);
    const double Travel=Pawn->GetActorLocation().X-Start.X;
    AddInfo(FString::Printf(TEXT("SWEEP u=%.6f cm/s travel=%.6f radius=%.6f"),Launch.X,Travel,Radius));
    TestTrue(TEXT("high-speed capsule blocked"),Launch.X>=24000. && Travel>200. && Travel<=349.-Radius+0.1);
    return true;
}
#endif
