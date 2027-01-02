#include "World/TerraSystemLinks.h"
#include "AM/Convergence/SteamDrive.h"
#include "Runes/RunePhysicsStepTime.h"
#include "World/ZoneStateSubsystem.h"
#include "Terrain/StTerrainWorld.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Materials/MaterialContactReactions.h"
#include "Materials/MaterialStateComponent.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RunePhysicsTypes.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "ProceduralMeshComponent.h"
#include "Data/MaterialVisualResolver.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include <cmath>
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#endif

namespace TerraRoute
{
    static bool Station(const WmsDry::FLabRoute& Route,const AStTerrainWorld* Terrain,FVector& Center)
    {
        if(!Terrain || !(Route.RadiusCm>0.) || !(Route.LimitK>0.)) return false;
        double Height=0.;
        if(!Terrain->SampleRegionHeightM(Route.StationCm.X*.01,Route.StationCm.Y*.01,Height)) return false;
        Center=FVector(Route.StationCm,Height*100.);
        return !Center.ContainsNaN();
    }

    static bool Inside(FVector Point,FVector Center,double Radius)
    {
        return !Point.ContainsNaN() && FMath::Abs(Point.Z-Center.Z)<=Radius &&
            FVector::DistSquared2D(Point,Center)<=Radius*Radius;
    }
}

namespace TerraRoute
{
    // One electrical/thermal transaction per world interval. Run whole
    // 5 ms solver steps first and solve the fractional tail at its actual
    // duration. Never stretch a switching frame or admit a longer frame.
    static bool AdvanceDrive(FTerraDriveState& Drive,double Dt,bool Powered)
    {
        constexpr double Quantum=.005;
        if(!(Dt>0. && Dt<=.64)) return false;
        const int32 Steps=FMath::FloorToInt(Dt/Quantum);
        const double Boundary=Steps*Quantum;
        if(!Steps || Boundary>=Dt) return TerraDrive::Advance(Drive,Dt,Powered);
        RunePhysicsStepTime::FLedger Clock;
        RunePhysicsStepTime::EFailure Why;
        RunePhysicsStepTime::FDuration Full,Tail;
        if(!Clock.Begin(Dt,Why) || !Clock.StageBoundary(Boundary,Full,Why) ||
           !Clock.Remaining(Tail,Why)) return false;
        auto Next=Drive;
        if(!TerraDrive::Advance(Next,Full.RoundedSeconds+Full.ResidualSeconds,Powered) ||
           !TerraDrive::Advance(Next,Tail.RoundedSeconds+Tail.ResidualSeconds,Powered)) return false;
        Drive=Next;
        return true;
    }

    // Preserve the supplied interval and each power transition. Two 60 Hz
    // calls and a 30 Hz call must see identical 5 ms steps AND tails.
    // Halving is exact in binary. Never publish a successful prefix.
    static bool AdvancePairedDrive(FTerraDriveState& Drive,double Dt,bool Powered)
    {
        if(!(Dt>0. && Dt<=.64)) return false;
        int32 Parts=1;
        while(Dt>.020) { Dt*=.5; Parts*=2; } // at most 32 parts
        if(Parts==1) return AdvanceDrive(Drive,Dt,Powered);
        auto Next=Drive;
        for(int32 I=0;I<Parts;++I)
            if(!AdvanceDrive(Next,Dt,Powered)) return false;
        Drive=Next;
        return true;
    }
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraPairedDriveTest,"Game.CE1.PairedDrive",
    EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FTerraPairedDriveTest::RunTest(const FString&)
{
    FTerraDriveState A,B;
    const double Dt=double(1.f/30.f);
    for(int32 N=0;N<360;++N)
    {
        const bool On=N<150;
        if(!TerraRoute::AdvancePairedDrive(A,Dt,On) ||
           !TerraRoute::AdvancePairedDrive(B,Dt*.5,On) ||
           !TerraRoute::AdvancePairedDrive(B,Dt*.5,On) ||
           !TerraDrive::Valid(A) || !TerraDrive::Valid(B) ||
           A.Elapsed!=B.Elapsed || A.Heat!=B.Heat || A.Work!=B.Work ||
           A.X!=B.X || A.Speed!=B.Speed || A.Vapor!=B.Vapor ||
           A.Kelvin!=B.Kelvin || A.RadiatedJ!=B.RadiatedJ ||
           A.Stop!=B.Stop || A.Energy!=B.Energy)
        {
            AddError(FString::Printf(TEXT("drive mismatch at interval %d"),N));
            return false;
        }
    }
    TestTrue(TEXT("powered then cooling"),FMath::Abs(A.Heat-10000.)<.001 && A.Work>0. && A.RadiatedJ>0.);
    TestTrue(TEXT("reject before splitting"),!TerraRoute::AdvancePairedDrive(A,.65,true)
        && A.Heat==B.Heat && A.Work==B.Work && A.Elapsed==B.Elapsed);
    return true;
}
#endif

bool FTerraSystemLinks::SwitchLabHeat(const FVector& Hit,bool Enabled)
{
    FVector Center;
    if(!TerraRoute::Station(LabRoute,RegionWorld.Get(),Center) ||
       !TerraRoute::Inside(Hit,Center,LabRoute.RadiusCm)) return false;
    // Only the station's OFF command acknowledges a breaker trip. It
    // restores neither power nor lost wall time, and never resets the piston.
    if(bDriveFault)
    {
        if(Enabled || !TerraDrive::Valid(LabDrive)) return false;
        bDriveFault=false;
    }
    if(Enabled && FParse::Param(FCommandLine::Get(),TEXT("TerraSteamDrive"))) LabDrive.Enabled=true;
    bLabHeating=Enabled;
    return true;
}

void FTerraSystemLinks::AdvanceLabHeat(UWorld* W,double Dt)
{
    FVector Center;
    if(!W || W->GetNetMode()==NM_Client || !(Dt>0.) || !FMath::IsFinite(Dt)) return;
    if(LabDrive.Enabled && !bDriveFault)
    {
        static const bool Paired=FParse::Param(FCommandLine::Get(),TEXT("TerraPairedDrive"));
        bDriveFault=!(Paired ? TerraRoute::AdvancePairedDrive(LabDrive,Dt,bLabHeating)
                            : TerraRoute::AdvanceDrive(LabDrive,Dt,bLabHeating));
        if(bDriveFault)
        {
            bLabHeating=false;
            UE_LOG(LogTemp,Warning,TEXT("Station circuit opened, rejected dt=%.9g"),Dt);
            return;
        }
    }
    if(!bLabHeating || !TerraRoute::Station(LabRoute,RegionWorld.Get(),Center)) return;
    const auto* Registry=W->GetSubsystem<UMaterialContactReactions>();
    const auto* Zones=W->GetSubsystem<UZoneStateSubsystem>();
    if(!Registry || !Zones) return;
    const auto Zone=Zones->ResolveZoneId();
    struct FLoad
    {
        FName Id;
        TWeakObjectPtr<UMaterialStateComponent> Body;
        double NeedJ,Rate;
    };
    TArray<FLoad,TInlineAllocator<16>> Loads;
    for(const auto& Weak:Registry->Materials())
    {
        const auto* State=Weak.Get();
        const auto* Body=State?State->GetOwner():nullptr;
        if(!IsValid(Body) || Body->IsHidden() || !Body->GetActorEnableCollision() ||
            !TerraRoute::Inside(Body->GetActorLocation(),Center,LabRoute.RadiusCm) ||
            Body->FindComponentByClass<UMaterialStateComponent>()!=State) continue;
        const FName Id=ZoneBodyPersistence::FindBodyId(Body);
        if(!ZoneBodyPersistence::ZoneMineralId(Id,Zones,Zone)) continue;
        const auto* Clock=Body->FindComponentByClass<URunePhysicsComponent>();
        const double Rate=Clock?RunePhysicsTuning::TimeRatePairClock(1.f,Clock->GetStellarField().TimeRate):1.;
        const auto& P=State->Profile;
        if(!(Rate>0.) || !(P.Temperature_K<LabRoute.LimitK) || !(P.InternalEnergy_J>0.)) continue;
        const double Need=double(State->GetMassKg())*P.EnthalpyJPerKgAtTemperature(float(LabRoute.LimitK))-P.InternalEnergy_J;
        if(Need>0. && FMath::IsFinite(Need)) Loads.Add(FLoad{Id,Weak,Need,Rate});
    }
    if(Loads.IsEmpty()) return;
    Loads.Sort([](const FLoad& A,const FLoad& B){return A.Id.LexicalLess(B.Id);});
    const double AvailableW=100000.-(LabDrive.Enabled && !bDriveFault ? TerraDrive::PowerW : 0.);
    const double ShareJ=AvailableW*Dt/Loads.Num();
    double BudgetJ=ShareJ*Loads.Num();
    for(const auto& Load:Loads)
    {
        auto* State=Load.Body.Get();
        if(!State || !IsValid(State->GetOwner()) || State->GetOwner()->IsHidden()) continue;
        const double Before=State->Profile.InternalEnergy_J;
        const double Request=FMath::Min3(Load.NeedJ,ShareJ*Load.Rate,BudgetJ);
        if(!(Request>0.) || !FMath::IsFinite(Request)) continue;
        float Target=float(Before+Request);
        if(double(Target)>Before+Request) Target=std::nextafter(Target,0.f);
        if(!(Target>Before)) continue;
        State->ApplyVolumetricHeatEnergy(float(Target-Before));
        const double Given=double(State->Profile.InternalEnergy_J)-Before;
        if(Given>0. && FMath::IsFinite(Given))
        {
            LabHeatJ+=Given;
            BudgetJ-=Given;
        }
    }
}

void FTerraSystemLinks::SyncLabGuide()
{
    const auto* Terrain=RegionWorld.Get();
    if(!Terrain || !FApp::CanEverRender() || Terrain->IsNetMode(NM_DedicatedServer) ||
        LabRoute.Waypoints.Num()<2) return;
    if(auto* Mark=LabMark.Get())
    {
        if(Mark->GetWorld()!=Terrain->GetWorld())
        {
            Mark->DestroyComponent();
            LabMark.Reset();
        }
        else
        {
            if(bLabMarkHot!=bLabHeating)
            {
                bLabMarkHot=bLabHeating;
                Mark->SetMaterial(1,UMaterialVisualResolver::Get().GetVisualMaterial(
                    bLabHeating?FName(TEXT("Gold")):FName(TEXT("Copper"))));
            }
            return;
        }
    }
    FVector Origin;
    if(!TerraRoute::Station(LabRoute,Terrain,Origin)) return;
    auto* Owner=Terrain->GetWorld()->GetWorldSettings();
    if(!Owner) return;
    auto* Mark=NewObject<UProceduralMeshComponent>(Owner,NAME_None,RF_Transient);
    Mark->SetAbsolute(true,true,true);
    Mark->SetWorldLocation(Origin);
    Mark->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Mark->SetGenerateOverlapEvents(false);
    Mark->SetCanEverAffectNavigation(false);
    Mark->SetCastShadow(false);
    for(int32 Slot=0;Slot<2;++Slot)
    {
        TArray<FVector> V,N;
        TArray<FVector2D> UV;
        TArray<int32> I;
        auto Quad=[&](FVector2D A,FVector2D B,double Width)
        {
            const FVector2D Axis=(B-A).GetSafeNormal();
            if(Axis.IsNearlyZero()) return;
            const FVector2D Side=FVector2D(-Axis.Y,Axis.X)*(.5*Width);
            const int32 Base=V.Num();
            for(auto Point:{A-Side,A+Side,B+Side,B-Side})
            {
                double Height=0.;
                if(!Terrain->SampleRegionHeightM(Point.X*.01,Point.Y*.01,Height)) Height=Origin.Z*.01;
                V.Add(FVector(Point,Height*100.+2.)-Origin);
                N.Add(FVector::UpVector);
                UV.Add(Point*.01);
            }
            I.Append({Base,Base+1,Base+2,Base,Base+2,Base+3});
        };
        if(Slot==0)
        {
            for(int32 K=1;K<LabRoute.Waypoints.Num();++K)
            {
                const auto A=LabRoute.Waypoints[K-1],B=LabRoute.Waypoints[K];
                const auto Axis=(B-A).GetSafeNormal();
                const auto Side=FVector2D(-Axis.Y,Axis.X)*(.22*LabRoute.WidthCm);
                const auto Tip=A+(B-A)*.68;
                if((Tip-LabRoute.StationCm).Size()<=LabRoute.RadiusCm) continue;
                const auto Tail=Tip-Axis*(.24*LabRoute.WidthCm);
                Quad(Tail+Side,Tip,6.);
                Quad(Tail-Side,Tip,6.);
            }
        }
        else
        {
            for(int32 K=0;K<48;++K)
            {
                const auto Rim=[&](double A)
                {
                    return LabRoute.StationCm+FVector2D(FMath::Cos(A),FMath::Sin(A))*LabRoute.RadiusCm;
                };
                Quad(Rim(K*UE_DOUBLE_PI/24.),Rim((K+.9)*UE_DOUBLE_PI/24.),9.);
            }
        }
        Mark->CreateMeshSection(Slot,V,I,N,UV,TArray<FColor>(),TArray<FProcMeshTangent>(),false);
        const FName Mat=Slot==0?FName(TEXT("Brass")):bLabHeating?FName(TEXT("Gold")):FName(TEXT("Copper"));
        Mark->SetMaterial(Slot,UMaterialVisualResolver::Get().GetVisualMaterial(Mat));
    }
    Mark->RegisterComponent();
    LabMark=Mark;
    bLabMarkHot=bLabHeating;
}

FString FTerraSystemLinks::LabGuide() const
{
    if(LabRoute.Waypoints.Num()<2) return {};
    const FVector2D Here(ViewerCm.X,ViewerCm.Y);
    const auto& Path=LabRoute.Waypoints;
    int32 Next=0;
    double Best=MAX_dbl;
    for(int32 I=0;I<Path.Num();++I)
    {
        const double D2=(Path[I]-Here).SizeSquared();
        if(D2<=Best){Best=D2; Next=I;}
    }
    if(Best<=FMath::Square(LabRoute.WidthCm) && Next+1<Path.Num()) ++Next;
    const auto Delta=(Path[Next]-Here)*.01;
    FString Guide=FString::Printf(TEXT("\nWGS • станция %.0f K • %s • %.2f кДж"),
        LabRoute.LimitK,bLabHeating?TEXT("нагрев"):TEXT("выкл."),LabHeatJ*.001);
    if(LabDrive.Enabled)
        Guide+=FString::Printf(TEXT("\n%s • %.1f K • пар %.3f г • %.1f кПа • ход %.1f см • работа %.1f Дж • отвод %.1f Дж"),
            bDriveFault?TEXT("Цепь разомкнута • Isa для сброса"):bLabHeating?TEXT("200 В / 10 А"):TEXT("Без питания"),
            LabDrive.Kelvin,LabDrive.Vapor*1000.,TerraDrive::Pressure(LabDrive)*.001,
            (LabDrive.X-.01)*100.,LabDrive.Work,LabDrive.RadiatedJ);
    if(auto* Pool=LabWaterBody.Get())
        if(const auto* Water=Pool->FindComponentByClass<UMaterialStateComponent>())
        {
            const auto Offset=(LabRoute.PoolCm-Here)*.01;
            Guide+=FString::Printf(TEXT("\n%s %.1f K • %.1f кг • X%+.1f Y%+.1f м"),
                Water->GetPhase()==EMaterialPhase::Solid?TEXT("Лёд"):
                Water->GetPhase()==EMaterialPhase::Liquid?TEXT("Водоём"):TEXT("Пар"),
                Water->Profile.Temperature_K,Water->GetMassKg(),Offset.X,Offset.Y);
        }
    if((Here-LabRoute.StationCm).Size()<=LabRoute.RadiusCm)
        return Guide+TEXT(" • Fehu включить / Isa выключить");
    return Guide+FString::Printf(TEXT(" • точка %d/%d (X%+.1f Y%+.1f м)"),Next+1,Path.Num(),Delta.X,Delta.Y);
}
