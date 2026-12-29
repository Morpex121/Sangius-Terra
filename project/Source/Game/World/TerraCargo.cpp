#include "World/TerraSystemLinks.h"
#include "GameFramework/Character.h"
// The stock component has a local owner but no transform parent.
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "Materials/MaterialInterface.h"
#include "ProceduralMeshComponent.h"
#include "KismetProceduralMeshLibrary.h"
#include "Data/MaterialVisualResolver.h"
#include "Levels/MaterialLabFixture.h"

namespace TerraCargo
{
    // A gathered canvas sack and a separate binding. The carrier capsule already
    // represents this load in movement. No second rigid body or material stock.
    static void Sew(UProceduralMeshComponent& Mesh,int32 Section,double Scale)
    {
        constexpr int32 Sides=24;
        const FVector2D Bag[]={{0.,-15.},{8.,-14.},{12.,-10.},{13.,-4.},{12.,5.},
            {9.,10.},{4.,14.},{3.5,16.},{6.,21.},{3.,19.},{0.,18.}};
        const FVector2D Cord[]={{3.8,13.8},{4.8,14.1},{4.9,14.8},{4.6,15.1},{4.8,15.6},{4.4,16.2},{3.,16.3}};
        const FVector2D* Profile=Section?Cord:Bag;
        const int32 Count=Section?UE_ARRAY_COUNT(Cord):UE_ARRAY_COUNT(Bag);
        TArray<FVector> V,N;
        TArray<int32> I;
        TArray<FVector2D> UV;
        TArray<FProcMeshTangent> T;
        for(int32 J=0;J<Count;++J)
        {
            const auto Slope=Profile[FMath::Min(J+1,Count-1)]-Profile[FMath::Max(J-1,0)];
            for(int32 K=0;K<=Sides;++K)
            {
                const double U=double(K)/Sides,A=U*2.*UE_DOUBLE_PI;
                const double X=FMath::Cos(A),Y=FMath::Sin(A);
                const double Gather=Section?0.:(J>=6?.14:.035);
                const double R=Profile[J].X*(1.+Gather*FMath::Cos(8.*A));
                V.Add(FVector(.77*R*X,R*Y,Profile[J].Y)*Scale);
                N.Add(FVector(Slope.Y*X/.77,Slope.Y*Y,-Slope.X).GetSafeNormal());
                UV.Add(FVector2D(U*2.,(Profile[J].Y+15.)/36.));
                T.Add(FProcMeshTangent(FVector(-.77*Y,X,0.).GetSafeNormal(),false));
                if(!J || !K) continue;
                const int32 D=V.Num()-1,B=D-Sides-1;
                if(Profile[J-1].X>0.) I.Append({B-1,D-1,B});
                if(Profile[J].X>0.) I.Append({B,D-1,D});
            }
        }
        Mesh.CreateMeshSection(Section,V,I,N,UV,TArray<FColor>(),T,false);
    }

    static UProceduralMeshComponent* Attach(ACharacter* Player,const FTerraCutReceipt& Lot,double BarM3,
        const FVector* Support=nullptr)
    {
        auto* Capsule=Player->GetCapsuleComponent();
        if(!Capsule) return nullptr;
        AActor* Owner=Player;
        if(!Owner) return nullptr;
        auto* Bag=NewObject<UProceduralMeshComponent>(Owner,NAME_None,RF_Transient);
        if(!Bag) return nullptr;
        if(!Support) Bag->SetupAttachment(Capsule);
        else Bag->SetAbsolute(true,true,true);
        Bag->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Bag->SetGenerateOverlapEvents(false);
        Bag->SetCanEverAffectNavigation(false);
        if(BarM3>0.)
        {
            // Rectangular 1:4:2 billet. GenerateBoxMesh takes half extents in cm.
            const double Unit=50.*FMath::Pow(BarM3/8.,1./3.);
            TArray<FVector> V,N;
            TArray<int32> I;
            TArray<FVector2D> UV;
            TArray<FProcMeshTangent> T;
            UKismetProceduralMeshLibrary::GenerateBoxMesh(FVector(Unit,4.*Unit,2.*Unit),V,I,N,UV,T);
            Bag->CreateMeshSection(0,V,I,N,UV,TArray<FColor>(),T,false);
            if(Support) Bag->SetWorldLocation(*Support+FVector(0,0,2.*Unit));
            else Bag->SetRelativeLocation(FVector(-.8*Capsule->GetUnscaledCapsuleRadius()-Unit,0.,20.));
            FName Id=Lot.Material;
            for(const auto& P:Lot.DustByMaterialKg) Id=P.Key;
            const auto* Data=UMaterialLabFixture::FindDataById(Id);
            if(auto* Visual=UMaterialVisualResolver::Get().GetVisualMaterialForData(Data))
                Bag->SetMaterial(0,Visual);
            Bag->RegisterComponent();
            return Bag;
        }
        // Visual calibration: a reference pack holds six litres of solid material.
        // Old receipts without composition retain the original mass-based size.
        const double Ratio=Lot.DustSolidM3>0.?Lot.DustSolidM3/.006:Lot.DustKg/15.;
        const double Scale=FMath::Clamp(FMath::Pow(Ratio,1./3.),.55,1.35);
        if(Support) Bag->SetWorldLocation(*Support+FVector(0,0,15.*Scale));
        else Bag->SetRelativeLocation(FVector(-.72*Capsule->GetUnscaledCapsuleRadius(),0.,20.));
        Sew(*Bag,0,Scale);
        Sew(*Bag,1,Scale);
        if(auto* Canvas=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_Canvas.MI_ST_Canvas")))
            Bag->SetMaterial(0,Canvas);
        if(auto* Cord=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_Hemp_Green_Roving_Coarse.MI_ST_Hemp_Green_Roving_Coarse")))
            Bag->SetMaterial(1,Cord);
        Bag->RegisterComponent();
        return Bag;
    }
}

// composite.py reduced to upright yaw. A uniform carrier cylinder and the
// carried shape share one centre of mass. Only the F11 observer uses this.
double FTerraSystemLinks::CarrierYawInverseMass(const FVector& Point,const FVector& Normal) const
{
    const auto* Move=LoadedMove.Get();
    const UPrimitiveComponent* Visual=CargoVisual.Get();
    const auto* Owner=Move?Cast<ACharacter>(Move->GetOwner()):nullptr;
    if(!Owner || !Visual || !(DryMass>0.f && AppliedCargo>0.)) return 0.;
    const auto* Capsule=Owner->GetCapsuleComponent();
    if(!Capsule) return 0.;
    const FVector Origin=Capsule->GetComponentLocation();
    const FVector Offset=(Visual->GetComponentLocation()-Origin)*.01;
    const FVector Com=Offset*(AppliedCargo/(DryMass+AppliedCargo));
    const double Radius=Capsule->GetScaledCapsuleRadius()*.01;
    const FVector Half=Visual->CalcBounds(FTransform::Identity).BoxExtent*.01;
    const double Own=AppliedCargo*(Half.X*Half.X+Half.Y*Half.Y)/(VisualBarM3>0.?3.:4.);
    const double Yaw=.5*DryMass*Radius*Radius+Own+
        DryMass*Com.SizeSquared2D()+AppliedCargo*(Offset-Com).SizeSquared2D();
    const double Arm=FVector::CrossProduct((Point-Origin)*.01-Com,Normal).Z;
    return Yaw>0. && FMath::IsFinite(Yaw+Arm)?Arm*Arm/Yaw:0.;
}

double FTerraSystemLinks::UnloadedMassKg(const UCharacterMovementComponent* Move) const
{
    return Move && Move==LoadedMove.Get()?DryMass:(Move?Move->Mass:0.);
}

FTerraCutReceipt FTerraSystemLinks::CargoPayload(int32 I) const
{
    auto Payload=Cuts[I];
    if(const auto* J=Partners.Find(I))
    {
        const auto& Other=Cuts[*J];
        Payload.DustKg+=Other.DustKg;
        Payload.DustSolidM3=Payload.DustSolidM3>0. && Other.DustSolidM3>0. ?
            Payload.DustSolidM3+Other.DustSolidM3:0.;
    }
    return Payload;
}

// The selected receipt owns a single display mesh, never a second WMS body.
// Refresh the support hit on the presentation clock, including after a deck moves.
void FTerraSystemLinks::SyncStock(APawn* Pawn)
{
    auto* Player=Cast<ACharacter>(Pawn);
    const int32 I=SelectedLot;
    const auto Clear=[this]()
    {
        if(auto* Old=StockVisual.Get()) Old->DestroyComponent();
        StockVisual.Reset();
        ShownLot=INDEX_NONE;
    };
    if(!IsValid(Player) || !Player->IsLocallyControlled() || !FApp::CanEverRender() ||
        CarriedIndex!=INDEX_NONE || !Cuts.IsValidIndex(I) || I>=Workshop.Cursor ||
        !Regions.IsValidIndex(ActiveRegion) || !(Cuts[I].DustKg>0.))
    {
        Clear();
        return;
    }
    const auto* Site=WarehouseOf(Cuts[I].Stock);
    FVector Pos;
    if(!Site || *Site!=Regions[ActiveRegion].Coord || !LocateDust(I,Player,Pos) ||
        Pos.ContainsNaN() || FVector::DistSquared(Pos,Player->GetActorLocation())>FMath::Square(DustRangeCm()))
    {
        Clear();
        return;
    }
    const int32 J=Partner(I);
    const auto* Op=BarOperations.Find(I);
    const double Volume=Op?Blends[*Op].FillM3:0.;
    if(ShownLot!=I || ShownPartner!=J || ShownBarM3!=Volume ||
        (StockVisual.IsValid() && StockVisual->GetOwner()!=Player))
    {
        Clear();
        ShownLot=I;
        ShownPartner=J;
        ShownBarM3=Volume;
        StockRefreshS=0.;
    }
    const double Now=TimeSeconds();
    if(Now<StockRefreshS) return;
    StockRefreshS=Now+(VisualPressure>0?.5:.2);
    FHitResult Hit;
    FCollisionQueryParams Query(SCENE_QUERY_STAT(TerraWarehouseSupport),false,Player);
    if(!Player->GetWorld()->LineTraceSingleByChannel(Hit,Pos+FVector(0,0,45),Pos-FVector(0,0,250),
        ECC_Visibility,Query) || Hit.bStartPenetrating || Hit.ImpactNormal.Z<.65)
    {
        if(StockVisual.IsValid()) StockVisual->SetVisibility(false);
        return;
    }
    if(!StockVisual.IsValid())
        StockVisual=TerraCargo::Attach(Player,CargoPayload(I),Volume,&Hit.ImpactPoint);
    if(auto* Mesh=StockVisual.Get())
    {
        const auto Local=Mesh->CalcBounds(FTransform::Identity);
        const FVector Center=Hit.ImpactPoint+FVector(0,0,Local.BoxExtent.Z-Local.Origin.Z);
        if(!Mesh->GetComponentLocation().Equals(Center,.1)) Mesh->SetWorldLocation(Center);
        Mesh->SetVisibility(true);
    }
}

void FTerraSystemLinks::SyncCarrier(APawn* Pawn)
{
    SyncStock(Pawn);
    auto* Player=Cast<ACharacter>(Pawn);
    const double Cargo=CargoKg();
    auto* Next=Player && Player->IsPlayerControlled() && Player->HasAuthority() &&
        Cargo>0. && FMath::IsFinite(Cargo) ? Player->GetCharacterMovement() : nullptr;
    const auto* Bar=BarOperations.Find(CarriedIndex);
    const double BarM3=Bar?Blends[*Bar].FillM3:0.;
    auto* Old=LoadedMove.Get();
    if(!Next && !Old && !CargoVisual.IsValid()) return;
    if(Next && Next==Old && AppliedCargo==Cargo && VisualStock==Cuts[CarriedIndex].Stock && VisualBarM3==BarM3 &&
        Next->Mass==AppliedMass && Next->MaxAcceleration==AppliedAcceleration &&
        Next->JumpZVelocity==AppliedJump && CargoVisual.IsValid()) return;
    if(Old)
    {
        // Preserve any externally replaced movement tuning on detach.
        if(Old->Mass==AppliedMass) Old->Mass=DryMass;
        if(Old->MaxAcceleration==AppliedAcceleration) Old->MaxAcceleration=DryAcceleration;
        if(Old->JumpZVelocity==AppliedJump) Old->JumpZVelocity=DryJump;
    }
    const bool Reuse=Next && Next==Old && AppliedCargo==Cargo && VisualBarM3==BarM3 &&
        VisualStock==Cuts[CarriedIndex].Stock && CargoVisual.IsValid();
    if(!Reuse && CargoVisual.IsValid()) CargoVisual->DestroyComponent();
    LoadedMove.Reset();
    AppliedCargo=0.;
    if(!Next || !(Next->Mass>0.f) || Cargo+Next->Mass>MAX_flt) return;
    DryMass=Next->Mass;
    DryAcceleration=Next->MaxAcceleration;
    DryJump=Next->JumpZVelocity;
    AppliedMass=float(double(DryMass)+Cargo);
    const float Ratio=DryMass/AppliedMass;
    // Fixed traction and takeoff impulse. Sprint and walking speed limits stay independent.
    AppliedAcceleration=DryAcceleration*Ratio;
    AppliedJump=DryJump*Ratio;
    Next->Mass=AppliedMass;
    Next->MaxAcceleration=AppliedAcceleration;
    Next->JumpZVelocity=AppliedJump;
    LoadedMove=Next;
    AppliedCargo=Cargo;
    VisualStock=Cuts[CarriedIndex].Stock;
    if(!Reuse)
    {
        const auto Payload=CargoPayload(CarriedIndex);
        VisualBarM3=BarM3;
        CargoVisual=TerraCargo::Attach(Player,Payload,BarM3);
    }
}
