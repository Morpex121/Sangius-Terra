#include "World/TerraSystemLinks.h"
#include "World/TerraHaulPath.h"
#include "Terrain/StTerrainWorld.h"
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
    static UProceduralMeshComponent* BuildFixture(ACharacter* Player,bool Depot)
    {
        auto* Mesh=NewObject<UProceduralMeshComponent>(Player,NAME_None,RF_Transient);
        Mesh->SetAbsolute(true,true,true);
        Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Mesh->SetGenerateOverlapEvents(false);
        Mesh->SetCanEverAffectNavigation(false);
        for(int32 Slot=0;Slot<2;++Slot)
        {
            TArray<FVector> Vertices,Normals;
            TArray<int32> Indices;
            TArray<FVector2D> UV;
            TArray<FProcMeshTangent> Tangents;
            auto Box=[&](FVector Center,FVector Half)
            {
                TArray<FVector> V,N;
                TArray<int32> I;
                TArray<FVector2D> U;
                TArray<FProcMeshTangent> T;
                UKismetProceduralMeshLibrary::GenerateBoxMesh(Half,V,I,N,U,T);
                for(int32 Index:I) Indices.Add(Vertices.Num()+Index);
                for(const FVector& Point:V) Vertices.Add(Point+Center);
                Normals.Append(N);
                UV.Append(U);
                Tangents.Append(T);
            };
            if(Depot)
            {
                if(Slot==0)
                {
                    for(double Side:{-1.,1.})
                    {
                        Box({0,Side*54,97},{5,5,116});
                        Box({0,Side*54,25},{28,6,5});
                    }
                    for(int32 Row=0;Row<4;++Row)
                        Box({0,0,124.+Row*18.},{4,51,8.5});
                    for(int32 Row=0;Row<5;++Row)
                        Box({-24.+12.*Row,0,205.-Row*3.},{6.5,72,2.5});
                }
                else
                {
                    for(double Side:{-1.,1.})
                    {
                        Box({0,Side*54,82},{6,6,5});
                        Box({0,Side*54,185},{6,6,5});
                        Box({Side*5,0,157},{1.5,19,3});
                        Box({Side*5,0,137},{1.5,19,3});
                        Box({Side*5,0,168},{1.5,9,7});
                        for(double End:{-1.,1.}) Box({Side*5,End*16,147},{1.5,3,9});
                    }
                }
            }
            else if(Slot==0)
            {
                Box({0,0,9},{31,23,2});
                for(double Sign:{-1.,1.})
                {
                    Box({0,Sign*22,16},{31,1,5});
                    Box({Sign*30,0,16},{1,21,5});
                }
            }
            else for(double Sign:{-1.,1.})
            {
                Box({0,Sign*16,2},{36,2,1.5});
                for(double End:{-1.,1.}) Box({End*20,Sign*16,5},{3,2,2});
            }
            Mesh->CreateMeshSection(Slot,Vertices,Indices,Normals,UV,TArray<FColor>(),Tangents,false);
            const auto* Data=UMaterialLabFixture::FindDataById(Slot?FName(TEXT("Iron")):FName(TEXT("Applewood")));
            if(Data) if(auto* Mat=UMaterialVisualResolver::Get().GetVisualMaterialForData(Data)) Mesh->SetMaterial(Slot,Mat);
        }
        Mesh->RegisterComponent();
        return Mesh;
    }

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

int32 FTerraSystemLinks::NearbyStock(const FVector& Eye)
{
    if(!Regions.IsValidIndex(ActiveRegion) || Workshop.Cursor<=0 || CarriedIndex!=INDEX_NONE) return INDEX_NONE;
    const auto Site=Regions[ActiveRegion].Coord;
    const auto Eligible=[&](int32 Index,const FVector& From,double& D2)
    {
        if(!Cuts.IsValidIndex(Index) || Index>=Workshop.Cursor || Index==Workshop.CastIndex) return false;
        const auto& C=Cuts[Index];
        const int32 J=Partner(Index);
        if(!(C.DustKg>0.) || (J!=INDEX_NONE && J<Index)) return false;
        const auto* At=WarehouseOf(C.Stock);
        const auto* Pos=WarehousePositions.Find(C.Stock);
        if(!At || *At!=Site || !Pos) return false;
        D2=FVector::DistSquared(*Pos,From);
        return D2<=FMath::Square(FMath::Min(1200.,DustRangeCm()));
    };
    const double Now=TimeSeconds();
    if(SearchRegion!=ActiveRegion)
    {
        SearchRegion=ActiveRegion;
        SearchCursor=0;
        NearbyLot=INDEX_NONE;
        NextSearchS=0.;
    }
    if(SearchCursor>0 || Now>=NextSearchS)
    {
        if(SearchCursor==0)
        {
            SearchOrigin=Eye;
            SearchBest=INDEX_NONE;
            BestRangeSq=MAX_dbl;
        }
        const int32 End=FMath::Min(Workshop.Cursor,SearchCursor+128);
        for(;SearchCursor<End;++SearchCursor)
        {
            double D2=0.;
            if(Eligible(SearchCursor,SearchOrigin,D2) && D2<BestRangeSq)
            {
                SearchBest=SearchCursor;
                BestRangeSq=D2;
            }
        }
        if(SearchCursor>=Workshop.Cursor)
        {
            NearbyLot=SearchBest;
            SearchCursor=0;
            NextSearchS=Now+(VisualPressure>0?.6:.25);
        }
    }
    double DistanceSq=0.;
    return Eligible(NearbyLot,Eye,DistanceSq)?NearbyLot:INDEX_NONE;
}

// The selected receipt owns a single display mesh, never a second WMS body.
// Refresh the support hit on the presentation clock, including after a deck moves.
void FTerraSystemLinks::SyncStock(APawn* Pawn)
{
    auto* Player=Cast<ACharacter>(Pawn);
    const int32 I=SelectedLot!=INDEX_NONE?SelectedLot:
        IsValid(Player) && Player->IsLocallyControlled() && FApp::CanEverRender()?
            NearbyStock(Player->GetActorLocation()):INDEX_NONE;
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

void FTerraSystemLinks::SyncHaul(APawn* Pawn)
{
    auto* Player=Cast<ACharacter>(Pawn);
    const auto& S=Workshop;
    const bool Loaded=S.HaulStage==2;
    const bool Visible=(Loaded || S.HaulStage==1) && IsValid(Player) && Player->IsLocallyControlled() &&
        FApp::CanEverRender() && Cuts.IsValidIndex(S.Cursor) &&
        FVector::DistSquared(S.WorkerCm,Player->GetActorLocation())<=FMath::Square(DustRangeCm());
    if(!Visible || (CartVisual.IsValid() && CartVisual->GetOwner()!=Player) ||
        (Visible && FreightStock!=Cuts[S.Cursor].Stock))
    {
        if(auto* Bag=FreightVisual.Get()) Bag->DestroyComponent();
        if(auto* Cart=CartVisual.Get()) Cart->DestroyComponent();
        CartVisual.Reset();
        FreightVisual.Reset();
        bCartSupported=false;
        CartNextTraceS=0.;
        if(!Visible) return;
    }
    const auto& Lot=Cuts[S.Cursor];
    FreightStock=Lot.Stock;
    const double Now=TimeSeconds();
    if(Now>=CartNextTraceS || FVector::DistSquared2D(CartGround,S.WorkerCm)>2500.)
    {
        CartNextTraceS=Now+(VisualPressure>0?.25:.1);
        FHitResult Hit;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(TerraHaulSupport),false,Player);
        const FVector Vertical(0.,0.,300.);
        bCartSupported=Player->GetWorld()->LineTraceSingleByObjectType(Hit,S.WorkerCm+Vertical,
            S.WorkerCm-Vertical,FCollisionObjectQueryParams(ECC_WorldStatic),Query) && !Hit.bStartPenetrating && Hit.ImpactNormal.Z>.55;
        CartGround=bCartSupported?Hit.ImpactPoint:S.WorkerCm;
        CartNormal=bCartSupported?Hit.ImpactNormal:FVector::UpVector;
    }
    if(!bCartSupported)
    {
        if(auto* Cart=CartVisual.Get()) Cart->SetVisibility(false);
        if(auto* Bag=FreightVisual.Get()) Bag->SetVisibility(false);
        return;
    }
    FVector Base=S.WorkerCm;
    Base.Z=CartGround.Z-((Base.X-CartGround.X)*CartNormal.X+(Base.Y-CartGround.Y)*CartNormal.Y)/CartNormal.Z;
    const auto Leg=TerraHaul::Plan(LabRoute,S.WorkerCm,Loaded?DeckPositionCm:Lot.PickupCm);
    FVector Axis=(Leg.Next-S.WorkerCm).GetSafeNormal2D();
    if(Axis.IsNearlyZero()) Axis=FVector::ForwardVector;
    const FQuat Rotation=FRotationMatrix::MakeFromZX(CartNormal,Axis).ToQuat();
    if(!CartVisual.IsValid())
    {
        CartVisual=TerraCargo::BuildFixture(Player,false);
    }
    CartVisual->SetWorldLocationAndRotation(Base,Rotation);
    CartVisual->SetVisibility(true);
    if(Loaded && !FreightVisual.IsValid()) FreightVisual=TerraCargo::Attach(Player,Lot,0.,&Base);
    if(auto* Bag=FreightVisual.Get())
    {
        Bag->SetVisibility(Loaded);
        const auto Bounds=Bag->CalcBounds(FTransform::Identity);
        Bag->SetWorldLocationAndRotation(Base+CartNormal*(11.+Bounds.BoxExtent.Z-Bounds.Origin.Z),Rotation);
    }
}

void FTerraSystemLinks::SyncDepot(APawn* Pawn)
{
    auto* Player=Cast<ACharacter>(Pawn);
    const auto* Terrain=RegionWorld.Get();
    if(!IsValid(Player) || !Player->IsLocallyControlled() || !Terrain || Depots.IsEmpty() || !FApp::CanEverRender() ||
        (DepotVisual.IsValid() && DepotVisual->GetOwner()!=Player))
    {
        if(auto* Old=DepotVisual.Get()) Old->DestroyComponent();
        DepotVisual.Reset();
        NextDepotS=0.;
        return;
    }
    const double Now=TimeSeconds();
    if(Now<NextDepotS) return;
    NextDepotS=Now+(VisualPressure>0?.6:.25);
    const FVector Eye=Player->GetActorLocation();
    const auto Here=Terrain->TerrainMeters(Eye);
    double Best=FMath::Square(VisualPressure>=2?28.:55.);
    const FRegionalDepot* Selected=nullptr;
    for(const auto& Depot:Depots)
    {
        const auto Site=Depot.Coord;
        const double D2=(FVector2D((Site.X+.5)*32.,(Site.Y+.5)*32.)-Here).SizeSquared();
        if(D2>=Best) continue;
        Best=D2;
        Selected=&Depot;
    }
    FVector Ground;
    double HeightM=0.;
    if(!Selected || !Terrain->LandCenter(Selected->Coord,Ground,HeightM))
    {
        if(auto* Old=DepotVisual.Get()) Old->SetVisibility(false);
        return;
    }
    if(!DepotVisual.IsValid()) DepotVisual=TerraCargo::BuildFixture(Player,true);
    if(auto* Sign=DepotVisual.Get())
    {
        if(!Sign->GetComponentLocation().Equals(Ground,.01)) Sign->SetWorldLocation(Ground);
        Sign->SetVisibility(true);
    }
}

void FTerraSystemLinks::SyncCarrier(APawn* Pawn)
{
    SyncDepot(Pawn);
    SyncHaul(Pawn);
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
