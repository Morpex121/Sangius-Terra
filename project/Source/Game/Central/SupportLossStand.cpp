#include "Central/SupportLossStand.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Playable/PlayableLabMapGate.h"

namespace TerraSupportCommand
{
    static bool Enabled(UWorld* W)
    {
#if WITH_DEV_AUTOMATION_TESTS
        return W && W->IsGameWorld() && PlayableLabMapGate::IsTerraLabMap(W->GetMapName())
            && FParse::Param(FCommandLine::Get(),TEXT("TerraSupportLab"));
#else
        return false;
#endif
    }

    static void Run(const TArray<FString>& Args,UWorld* W)
    {
        if(!Enabled(W) || Args.Num()!=1) return;
        const FName Action(*Args[0]);
        for(TActorIterator<ASupportLossStand> It(W);It;++It)
        {
            if(Action==TEXT("Close")) It->Destroy();
            else It->Operate(Action);
            return;
        }
        auto* PC=W->GetFirstPlayerController();
        if(Action!=TEXT("Show") || !PC || !PC->GetPawn()) return;
        FVector Eye;
        FRotator View;
        PC->GetPlayerViewPoint(Eye,View);
        const FRotator Yaw(0,View.Yaw,0);
        const FVector Base=Eye+Yaw.Vector()*420.-FVector(0,0,120.);
        FActorSpawnParameters Params;
        Params.ObjectFlags|=RF_Transient;
        Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        if(auto* Stand=W->SpawnActor<ASupportLossStand>(Base,Yaw,Params))
            Stand->Operate(TEXT("Reset"));
    }
#if WITH_DEV_AUTOMATION_TESTS
    static FAutoConsoleCommandWithWorldAndArgs Command(TEXT("TL.Support"),
        TEXT("With -TerraSupportLab in TerraLab: Show, Left, Right, Reset, Close"),
        FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
#endif
}

ASupportLossStand::ASupportLossStand()
{
    PrimaryActorTick.bCanEverTick=true;
    PrimaryActorTick.TickGroup=TG_PostPhysics;
    SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Guide")));

    auto Block=[&](FName Name,FVector Offset,FVector Scale){
        auto* Part=CreateDefaultSubobject<UStaticMeshComponent>(Name);
        Part->SetupAttachment(GetRootComponent());
        Part->SetMobility(EComponentMobility::Movable);
        Part->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Part->SetGenerateOverlapEvents(false);
        Part->SetCanEverAffectNavigation(false);
        Part->SetRelativeLocation(Offset);
        Part->SetRelativeScale3D(Scale);
        return Part;
    };
    Block(TEXT("Plane"),FVector(0,0,-3),FVector(.54,2.4,.06));
    Left=Block(TEXT("LeftPin"),FVector(0,-75,50),FVector(.09,.09,1));
    Right=Block(TEXT("RightPin"),FVector(0,75,50),FVector(.09,.09,1));
    Bar=Block(TEXT("Beam"),FVector(0,0,105),FVector(.1,2,.1));
    auto* Label=CreateDefaultSubobject<UTextRenderComponent>(TEXT("Controls"));
    Label->SetupAttachment(GetRootComponent());
    Label->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Label->SetRelativeLocation(FVector(0,0,145.));
    Label->SetRelativeRotation(FRotator(0,180,0));
    Label->SetWorldSize(10.f);
    Label->SetHorizontalAlignment(EHTA_Center);
    Label->SetText(FText::FromString(TEXT("GUIDED BEAM    /    20 kg\nF7  Left    F8  Right    F9  Reset")));
    for(int32 Sign:{-1,1})
        Block(Sign<0?TEXT("RailA"):TEXT("RailB"),FVector(0,Sign*103.,60.),FVector(.04,.04,1.2));
}

void ASupportLossStand::BeginPlay()
{
    Super::BeginPlay();
    if(!TerraSupportCommand::Enabled(GetWorld())) { Destroy(); return; }
    auto* Cube=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube"));
    if(!Cube) { Destroy(); return; }
    TInlineComponentArray<UStaticMeshComponent*> Blocks(this);
    for(auto* Block:Blocks) Block->SetStaticMesh(Cube);
    Present();
}

void ASupportLossStand::Present()
{
    Bar->SetRelativeLocation(FVector(0,0,State.z*100.));
    Left->SetVisibility(State.supports[0].attached);
    Right->SetVisibility(State.supports[1].attached);
}

bool ASupportLossStand::Operate(FName Action)
{
    if(!TerraSupportCommand::Enabled(GetWorld())) return false;
    if(Action==TEXT("Reset")) State=TerraSupportLab::Beam();
    else if(Action==TEXT("Left") || Action==TEXT("Right")){
        if(!State.detach(Action==TEXT("Left")?0:1)) return false;
    } else return false;
    Present();
    UE_LOG(LogTemp,Display,TEXT("SMS_ACTION %s t=%.9g z=%.9g left=%d right=%d"),*Action.ToString(),State.time,State.z,
        State.supports[0].attached,State.supports[1].attached);
    return true;
}

void ASupportLossStand::Tick(float Seconds)
{
    Super::Tick(Seconds);
    if(auto* PC=GetWorld()->GetFirstPlayerController()){
        if(PC->WasInputKeyJustPressed(EKeys::F7)) Operate(TEXT("Left"));
        if(PC->WasInputKeyJustPressed(EKeys::F8)) Operate(TEXT("Right"));
        if(PC->WasInputKeyJustPressed(EKeys::F9)) Operate(TEXT("Reset"));
    }
    const bool HadContact=State.grounded;
    const bool First=State.time==0.;
    const double OldReaction=State.reaction;
    if(!State.step(Seconds)) return;
    if(!HadContact) Present();
    if(First || OldReaction!=State.reaction || HadContact!=State.grounded)
        UE_LOG(LogTemp,Display,TEXT("SMS_STEP t=%.12g z=%.12g v=%.12g R=%.12g guide=%.12g toi=%.12g impulse=%.12g loss=%.12g drift=%.12g"),
            State.time,State.z,State.v,State.reaction,State.guide,State.hit,State.impactJ,State.dissipated,State.energy()+State.dissipated-196.2);
}
