#include "Terrain/TerraFirebreak.h"
#include "Terrain/StTerrainWorld.h"
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemLinks.h"
#include "Physics/ChemTuning.h"
#include "Runes/RuneEffects.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "InputCoreTypes.h"

bool FTerraFirebreak::Enabled()
{
    return FParse::Param(FCommandLine::Get(),TEXT("TerraFirebreak"));
}

bool FTerraFirebreak::Store(TArray<uint8>& Data) const
{
    if(!Terrain) return false;
    Data.Reset();
    FMemoryWriter Out(Data,true);
    int32 Version=1,Seed=Terrain->Seed,ClockValue=Step,Seq=LastCommand,DistanceSteps=FarSteps;
    double Debt=Carry;
    Out << Version << Seed << ClockValue << Seq << DistanceSteps << Debt;
    for(int32 I=0;I<Count;++I)
    {
        int32 StableSite=I;
        FTree Tree=Cells[I];
        Out << StableSite << Tree.Fuel << Tree.Kelvin << Tree.Removed << Tree.Burned;
    }
    return !Out.IsError();
}

bool FTerraFirebreak::Read(const TArray<uint8>& Data)
{
    if(Data.IsEmpty()) return true; // pre-plot World v2
    if(Data.Num()!=28+14*Count) return false;
    FMemoryReader In(Data,true);
    int32 Version=0,Seed=0;
    In << Version << Seed << Step << LastCommand << FarSteps << Carry;
    if(In.IsError() || Version!=1 || Seed!=Terrain->Seed || Step<0 || FarSteps<0 ||
        FarSteps>Step || LastCommand<0 || !FMath::IsFinite(Carry) || Carry<0.) return false;
    for(int32 I=0;I<Count;++I)
    {
        int32 Key=-1;
        auto& Tree=Cells[I];
        In << Key << Tree.Fuel << Tree.Kelvin << Tree.Removed << Tree.Burned;
        if(Key!=I || Tree.Fuel<0 || Tree.Fuel>32 || !(Tree.Kelvin>=0.f && Tree.Kelvin<=1200.f) ||
            Tree.Removed>1 || (Tree.Removed && I!=2) || Tree.Burned!=uint8(Tree.Fuel<32)) return false;
    }
    return !In.IsError() && In.AtEnd();
}

bool FTerraFirebreak::Setup(AStTerrainWorld& Owner,const TArray<uint8>& Data)
{
    Terrain=&Owner;
    if(!Read(Data)) return false;
    UStaticMesh* Stem=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    UStaticMesh* Branch=LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cone.Cone"));
    if(!Stem || !Branch) return false;
    UStaticMesh* TreeModel=LoadObject<UStaticMesh>(nullptr,TEXT("/Game/HighPoly_Tree_Model/Meshes/SM_HP_Tree.SM_HP_Tree"),nullptr,LOAD_NoWarn);
    const double ModelHeight=TreeModel?2.*TreeModel->GetBounds().BoxExtent.Z:0.;
    for(int32 I=0;I<Count;++I)
    {
        const double X=400.+310.*I,Y=-1190.;
        double Alt=0.;
        if(!Owner.SampleRegionHeightM(.01*X,.01*Y,Alt)) return false;
        Sites[I]=FVector(X,Y,100.*Alt);
    }
    for(int32 I=0;I<Count;++I)
    {
        auto MakePart=[&](UStaticMesh* Mesh,const FVector& Size,float Offset)
        {
            auto* C=NewObject<UStaticMeshComponent>(&Owner);
            C->SetMobility(EComponentMobility::Movable);
            C->SetStaticMesh(Mesh);
            C->SetCollisionProfileName(TEXT("BlockAll"));
            C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            C->SetGenerateOverlapEvents(false);
            C->SetCanEverAffectNavigation(false);
            C->SetupAttachment(Owner.GetRootComponent());
            Owner.AddInstanceComponent(C);
            C->RegisterComponent();
            C->SetWorldLocation(Sites[I]+FVector(0,0,Offset));
            C->SetWorldScale3D(Size);
            C->ComponentTags.Add(FName(*FString::Printf(TEXT("Firebreak_%d_%d"),Owner.Seed,I)));
            C->CreateDynamicMaterialInstance(0);
            return C;
        };
        Trunks[I]=MakePart(Stem,FVector(.62,.62,3.8),178.f);
        Crowns[I]=MakePart(Branch,FVector(2.4,2.4,3.6),344.f);
        if(ModelHeight>1.)
        {
            const double Scale=510./ModelHeight;
            const double Floor=TreeModel->GetBounds().Origin.Z-ModelHeight*.5;
            Foliage[I]=MakePart(TreeModel,FVector(Scale),float(-Floor*Scale));
        }
    }
    Present();
    return true;
}

void FTerraFirebreak::Present()
{
    for(int32 I=0;I<Count;++I)
    {
        auto* Stem=Trunks[I].Get();
        auto* Crown=Crowns[I].Get();
        if(!Stem || !Crown) continue;
        const FTree& T=Cells[I];
        const bool Standing=!T.Removed && T.Fuel>0;
        const bool Visible=!Remote && Standing;
        Stem->SetVisibility(!Remote);
        Stem->SetWorldScale3D(Standing?FVector(.62,.62,3.8):FVector(.62,.62,.20));
        Stem->SetWorldLocation(Sites[I]+FVector(0.,0.,Standing?178.:7.));
        Stem->SetCollisionEnabled(Visible?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision);

        const bool Hot=T.Kelvin>=ChemTuning::WoodIgnitionTemperatureK && Standing;
        if(auto* Leaves=Foliage[I].Get()) Leaves->SetVisibility(Visible);
        Crown->SetVisibility(Visible && (Hot || !Foliage[I].IsValid()));
        const FLinearColor Black(.045f,.025f,.012f);
        const FLinearColor Fire(4.f,.28f,.02f);
        const FLinearColor Leaf=I==2?FLinearColor(.68f,.44f,.055f):FLinearColor(.065f,.36f,.14f);
        if(auto* M=Cast<UMaterialInstanceDynamic>(Stem->GetMaterial(0)))
            M->SetVectorParameterValue(TEXT("Color"),Hot?Fire:T.Burned?Black:FLinearColor(.22f,.095f,.035f));
        if(auto* M=Cast<UMaterialInstanceDynamic>(Crown->GetMaterial(0)))
            M->SetVectorParameterValue(TEXT("Color"),Hot?Fire:T.Burned?Black:Leaf);
    }
}

bool FTerraFirebreak::Apply(EAction Action,int32 Index,int32 Sequence)
{
    auto* F=Terrain?FTerraWorldFrame::Get(Terrain->GetWorld()):nullptr;
    if(!F || !F->CanSimulate() || !Terrain->HasAuthority() || Remote || LastCommand==MAX_int32 ||
       Index<0 || Index>=Count || Sequence!=LastCommand+1) return false;
    auto& T=Cells[Index];
    if(T.Removed || T.Fuel==0) return false;
    if(Action==EAction::Cut)
    {
        if(Index!=2) return false;
        T.Removed=1; // retained fuel is out of the standing network, no second wood credit
    }
    else if(Action==EAction::Light)
    {
        if(Index!=0 || T.Burned || T.Kelvin>=ChemTuning::WoodIgnitionTemperatureK ||
            F->Links->LocalAirFraction(Sites[Index])<=0.f) return false;
        T.Kelvin=ChemTuning::WoodIgnitionTemperatureK+25.f;
    }
    else
    {
        if(Action!=EAction::Warm && Action!=EAction::Cool) return false;
        FFieldState Field{};
        Field.Temperature=T.Kelvin;
        URuneEffects::ApplyRuneById(Action==EAction::Warm?ERuneId::Fehu:ERuneId::Isa,Field,1.f);
        if(!FMath::IsFinite(Field.Temperature)) return false;
        T.Kelvin=FMath::Clamp(Field.Temperature,0.f,1200.f);
    }
    LastCommand=Sequence;
    Present();
    return true;
}

bool FTerraFirebreak::ApplyHit(const FVector& Hit,bool Warming)
{
    if(Hit.ContainsNaN() || LastCommand==MAX_int32) return false;
    for(int32 I=0;I<Count;++I)
        if(FVector::Dist2D(Hit,Sites[I])<60. && Hit.Z>=Sites[I].Z-15. && Hit.Z<=Sites[I].Z+380.)
            return Apply(Warming?EAction::Warm:EAction::Cool,I,LastCommand+1);
    return false;
}

void FTerraFirebreak::Simulate(const FTerraSystemLinks& Environment)
{
    // Experimental surface-fuel patches, not a closed combustion reactor.
    // Neighbours read a common time slice, so a signal travels at most one edge.
    float Incoming[Count]={};
    bool Burning[Count]={};
    for(int32 I=0;I<Count;++I)
    {
        const auto& T=Cells[I];
        if(T.Removed || !T.Fuel || T.Kelvin<ChemTuning::WoodIgnitionTemperatureK) continue;
        const float Air=Environment.LocalAirFraction(Sites[I]);
        if(!(Air>0.f)) continue;
        Burning[I]=true;
        for(int32 J=0;J<Count;++J)
        {
            if(I==J || Cells[J].Removed || !Cells[J].Fuel || FVector::Dist2D(Sites[I],Sites[J])>340.) continue;
            const float RH=Environment.LocalHumidity(Sites[J],293.15f,Environment.BackgroundHumidity);
            Incoming[J]+=ChemTuning::WoodBurnTemperatureDelta*Air*(1.f-.5f*FMath::Clamp(RH,0.f,1.f));
        }
    }
    for(int32 I=0;I<Count;++I)
    {
        auto& T=Cells[I];
        if(T.Removed) continue;
        if(Burning[I])
        {
            T.Burned=1;
            --T.Fuel;
            T.Kelvin=T.Fuel?FMath::Min(780.f,T.Kelvin+ChemTuning::WoodBurnTemperatureDelta):293.15f;
        }
        else if(T.Fuel)
        {
            T.Kelvin=FMath::Clamp(T.Kelvin+Incoming[I]+(293.15f-T.Kelvin)*.0125f,0.f,1200.f);
        }
    }
    ++Step;
    if(Remote) ++FarSteps;
}

void FTerraFirebreak::Advance(double Seconds,const FVector& Player)
{
    auto* F=FTerraWorldFrame::Get(Terrain->GetWorld());
    if(!F || !F->CanSimulate() || !Terrain->HasAuthority() || Player.ContainsNaN() ||
        Seconds<0. || !FMath::IsFinite(Carry+Seconds)) return;
    const bool Away=FVector::Dist2D(Player,Sites[2])>3000.;
    const bool Change=Away!=Remote;
    Remote=Away;
    Carry+=Seconds;
    int32 Budget=64;
    while(Carry>=.25 && Budget-->0 && Step<MAX_int32)
    {
        Simulate(*F->Links);
        Carry-=.25;
    }
    if(Change || (!Remote && Budget<64)) Present();
}

FString FTerraFirebreak::Summary() const
{
    FString Text=FString::Printf(TEXT("seed=%d step=%d far=%d seq=%d carry=%.9g"),Terrain->Seed,Step,FarSteps,LastCommand,Carry);
    for(int32 I=0;I<Count;++I)
    {
        const auto& T=Cells[I];
        Text+=FString::Printf(TEXT(" site%d=%d,%.9g,%d,%d"),I,T.Fuel,T.Kelvin,T.Removed,T.Burned);
    }
    return Text;
}

FString FTerraFirebreak::StatusText() const
{
    const auto& T=Cells[2];
    const TCHAR* Help=Remote ? TEXT("Просека вдали  •  огонь продолжает распространяться по соседним деревьям") :
        TEXT("Просека    Home  поджечь    End  срубить    Fehu / Isa  по стволу");
    return FString::Printf(TEXT("%s\nЦентр  %s  %.0f K     •     Дальний край  %s"),
        Help,T.Removed?TEXT("срублен"):!T.Fuel?TEXT("пень"):TEXT("стоит"),
        T.Kelvin,Cells[4].Burned?TEXT("следы огня"):TEXT("цел"));
}

void FTerraFirebreak::Tick(float Dt)
{
    UWorld* W=Terrain->GetWorld();
    auto* PC=W?W->GetFirstPlayerController():nullptr;
    APawn* Pawn=PC?PC->GetPawn():nullptr;
    if(!Pawn) return;
#if WITH_DEV_AUTOMATION_TESTS
    if(FParse::Param(FCommandLine::Get(),TEXT("TerraFirebreakProbe")) &&
       FPaths::ProjectSavedDir().Contains(TEXT("WorldProbe-"))) return;
#endif
    Advance(Dt,Pawn->GetActorLocation());
    if(!Remote && LastCommand<MAX_int32)
    {
        if(PC->WasInputKeyJustPressed(EKeys::Home)) Apply(EAction::Light,0,LastCommand+1);
        else if(PC->WasInputKeyJustPressed(EKeys::End)) Apply(EAction::Cut,2,LastCommand+1);
    }
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "EngineUtils.h"
#include "Playable/PlayableLabDirector.h"
#include "Terrain/StTerrainForestSave.h"
#include "Misc/Crc.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraClearingContinuityTest,"Game.Central.Firebreak",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FTerraClearingContinuityTest::RunTest(const FString&)
{
    int32 Phase=0;
    if(!FParse::Param(FCommandLine::Get(),TEXT("TerraFirebreakProbe")) ||
       !FParse::Value(FCommandLine::Get(),TEXT("GrovePhase="),Phase) || Phase<1 || Phase>5 ||
       !FPaths::ProjectSavedDir().Contains(TEXT("WorldProbe-"))) return false;
    UWorld* W=nullptr;
    for(const auto& C:GEngine->GetWorldContexts())
        if(C.WorldType==EWorldType::Game && FTerraWorldFrame::Get(C.World())) W=C.World();
    if(!TestNotNull(TEXT("game world"),W)) return false;
    TActorIterator<APlayableLabDirector> Lab(W);
    TActorIterator<AStTerrainWorld> TerrainIt(W);
    auto* F=FTerraWorldFrame::Get(W);
    auto* PC=W->GetFirstPlayerController();
    APawn* Player=PC?PC->GetPawn():nullptr;
    if(!TestTrue(TEXT("single scene ready"),Lab && TerrainIt && Player && F->CanSimulate())) return false;
    auto* Land=*TerrainIt;
    ++TerrainIt;
    if(!TestTrue(TEXT("one terrain owner"),!TerrainIt)) return false;
    if(Phase==4)
        return TestTrue(TEXT("legacy forest section"),!Land->Firebreak && Lab->SaveJournalForPlayer());
    if(!TestTrue(TEXT("registered firebreak"),Land->Firebreak.IsValid())) return false;
    auto& Plot=*Land->Firebreak;
    using Action=FTerraFirebreak::EAction;
    const auto Move=[&](bool Away)
    {
        const double X=Away?5500.:0.;
        double Alt=0.;
        if(!Land->SampleRegionHeightM(.01*X,0.,Alt) ||
            !Player->SetActorLocation(FVector(X,0.,100.*Alt+200.),false,nullptr,ETeleportType::TeleportPhysics)) return false;
        Plot.Advance(0.,Player->GetActorLocation());
        return Plot.Remote==Away;
    };
    const auto Blocked=[&]()
    {
        FHitResult Hit;
        const FVector Center=Plot.Sites[2]+FVector(0,0,180);
        return Plot.Trunks[2].IsValid() && Plot.Trunks[2]->LineTraceComponent(Hit,Center-FVector(100,0,0),Center+FVector(100,0,0),FCollisionQueryParams()) &&
            Plot.Trunks[2]->IsCollisionEnabled();
    };
    if(Phase==5)
        return TestTrue(TEXT("absent plot loads as undamaged forest"),F->Revision()==1 &&
           Plot.Step==0 && Plot.LastCommand==0 && Plot.Cells[2].Fuel==32 && Blocked());
    const bool Cut=FParse::Param(FCommandLine::Get(),TEXT("GroveCut"));
    if(Phase!=3)
    {
        if(!TestTrue(TEXT("clean plot"),F->Revision()==0 && Plot.Step==0 && Move(false) && Blocked())) return false;
        const float Prev=Plot.Cells[0].Kelvin;
        if(!TestTrue(TEXT("field heat, duplicate and lighting"),
            Plot.Apply(Action::Warm,0,1) && Plot.Cells[0].Kelvin>Prev &&
            !Plot.Apply(Action::Warm,0,1) && Plot.Apply(Action::Light,0,2) && !Plot.Apply(Action::Light,0,3))) return false;
        Plot.Advance(.75,Player->GetActorLocation());
        if(Cut && (!Plot.Apply(Action::Cut,2,3) || Plot.Apply(Action::Cut,2,4))) return false;
        if(!TestTrue(TEXT("passage reflects actual bridge"),Blocked()!=Cut && Move(true) &&
            !Plot.Trunks[2]->IsCollisionEnabled())) return false;
        Plot.Advance(1.625,Player->GetActorLocation());
        if(Phase==2)
        {
            if(!TestTrue(TEXT("whole world commit during remote fire"),Lab->SaveJournalForPlayer() && F->Revision()==1)) return false;
            AddInfo(TEXT("GROVE_SAVE ")+Plot.Summary());
            return true;
        }
    }
    else
    {
        const auto* Record=Cast<UStTerrainForestSave>(F->Read(FTerraWorldFrame::Forest));
        TArray<uint8> Encoded;
        if(!TestTrue(TEXT("recover typed section and partial step"),F->Revision()==1 && Record && Plot.Store(Encoded) &&
           Record->FirebreakV1==Encoded && Move(true))) return false;
        AddInfo(TEXT("GROVE_LOAD ")+Plot.Summary());
    }
    if(!TestTrue(TEXT("same checkpoint before late steps"),Plot.Step==9 && Plot.FarSteps==6 &&
       Plot.Carry==.125 && Plot.Cells[0].Burned && bool(Plot.Cells[2].Removed)==Cut &&
       Plot.LastCommand==(Cut?3:2) && !Plot.Cells[4].Burned)) return false;
    Plot.Advance(13.625,Player->GetActorLocation());
    if(!TestTrue(TEXT("return from remote simulation"),Move(false))) return false;
    if(!TestTrue(TEXT("reject replay on return"),!Plot.Apply(Action::Warm,4,1) &&
       (!Cut || !Plot.Apply(Action::Cut,2,4)))) return false;
    TArray<uint8> Bytes;
    if(!Plot.Store(Bytes)) return false;
    AddInfo(FString::Printf(TEXT("GROVE_RESULT %s crc=%08x"),*Plot.Summary(),FCrc::MemCrc32(Bytes.GetData(),Bytes.Num())));
    return TestTrue(TEXT("consequence past break follows fuel connectivity"),
        Plot.Step==64 && Plot.FarSteps==61 && !Plot.Remote &&
        !Blocked() && Plot.Cells[4].Burned==uint8(!Cut) &&
        (Cut?Plot.Cells[4].Fuel==32:Plot.Cells[4].Fuel<32));
}
#endif

#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Terrain/TerraFirebreak.h"
#include "Terrain/StTerrainWorld.h"
#include "World/TerraWorldFrame.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "InputKeyEventArgs.h"
#include "UnrealClient.h"

class FFirebreakKeyRoute final : public IAutomationLatentCommand
{
    FAutomationTestBase* Test;
    int32 Phase=0;
    uint64 Frame=0;
    double Next=0.;
public:
    explicit FFirebreakKeyRoute(FAutomationTestBase* In):Test(In){}
    virtual bool Update() override
    {
        if(Frame==GFrameCounter) return false;
        Frame=GFrameCounter;
        auto* View=GEngine->GameViewport.Get();
        auto* W=View?View->GetWorld():nullptr;
        auto* PC=W?W->GetFirstPlayerController():nullptr;
        auto* WorldFrame=W?FTerraWorldFrame::Get(W):nullptr;
        if(!Test->TestTrue(TEXT("isolated viewport"),PC && View->Viewport && WorldFrame &&
            FPaths::ProjectSavedDir().Contains(TEXT("WorldProbe-")))) return true;
        TActorIterator<AStTerrainWorld> Land(W);
        if(!Test->TestTrue(TEXT("live plot"),Land && Land->Firebreak.IsValid())) return true;
        auto& Plot=*Land->Firebreak;
        const double Now=W->GetTimeSeconds();
        if(Now<Next) return false;
        auto Key=[&](FKey K,EInputEvent E)
        {
            View->InputKey(FInputKeyEventArgs(View->Viewport,FInputDeviceId::CreateFromInternalId(0),K,E,
                E==IE_Pressed?1.f:0.f,false,FPlatformTime::Cycles64()));
        };
        auto Aim=[&](int32 Index)
        {
            FVector Eye; FRotator Rotation;
            PC->GetPlayerViewPoint(Eye,Rotation);
            PC->SetControlRotation((Plot.Sites[Index]+FVector(0,0,180)-Eye).Rotation());
        };
        switch(Phase++)
        {
        case 0:
            if(!Test->TestTrue(TEXT("clean plot, automatic clock"),!Plot.Remote && Plot.Step>0 &&
                WorldFrame->Revision()==0 && Plot.LastCommand==0)) return true;
            Aim(2); Next=Now+.6; break;
        case 1:
            FScreenshotRequest::RequestScreenshot(TEXT("ClearingBefore.png"),true,false);
            Key(EKeys::Home,IE_Pressed);break;
        case 2:Key(EKeys::Home,IE_Released);Next=Now+.6;break;
        case 3:
            if(!Test->TestTrue(TEXT("Home started real burn"),Plot.Cells[0].Burned && Plot.Cells[0].Fuel<32)) return true;
            Key(EKeys::End,IE_Pressed);break;
        case 4:Key(EKeys::End,IE_Released);Next=Now+.4;break;
        case 5:
            if(!Test->TestTrue(TEXT("End cuts once"),Plot.Cells[2].Removed && Plot.LastCommand==2)) return true;
            FScreenshotRequest::RequestScreenshot(TEXT("ClearingAfter.png"),true,false);
            Key(EKeys::F5,IE_Pressed);break;
        case 6:Key(EKeys::F5,IE_Released);Next=Now+.5;break;
        default:
            Test->AddInfo(TEXT("GROVE_INPUT ")+Plot.Summary());
            Test->TestTrue(TEXT("F5 committed world"),WorldFrame->Revision()==1);
            return true;
        }
        return false;
    }
};
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraFirebreakInputTest,"Game.Central.GroveKeys",
    EAutomationTestFlags::ClientContext|EAutomationTestFlags::EngineFilter)
bool FTerraFirebreakInputTest::RunTest(const FString&)
{
    ADD_LATENT_AUTOMATION_COMMAND(FFirebreakKeyRoute(this));
    return true;
}
#endif
