#include "Playable/PlayableLabDirector.h"
#include "Playable/PlayableYardSave.h"
#include "Data/MaterialData.h"
#include "SMS/SmsConnectivity.h"
#include "SMS/SmsYardResponse.h"
#include "SMS/SmsSection3D.h"
#include "Runes/GravityWellActor.h"
#include "EngineUtils.h"
#include "Materials/MaterialStateComponent.h"
#include "Physics/PhysicalUnits.h"
#include "World/TerraWorldFrame.h"
#include "World/TerraSystemLinks.h"
#include "Components/PrimitiveComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Levels/ZoneBodyPersistence.h"
#include "Levels/ZoneBodyRestore.h"
#include "Levels/MaterialLabFixture.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"

namespace PlayableJoint
{
    static TArray<int32> Partition(int32 Links)
    {
        std::vector<std::pair<int,int>> Edges;
        for(int I=0;I<2;++I)
            if(Links & (1<<I)) Edges.emplace_back(0,I+1);
        std::vector<int> Labels;
        int Count=0;
        SmsNative::SmsComponentsFull(3,Edges,Labels,Count);
        TArray<int32> Groups;
        for(int Label:SmsNative::SmsCanonicalPartition(Labels)) Groups.Add(Label);
        return Groups;
    }
    // Yard members are rectangular timbers. Deck spans local Y, blocks span X.
    // Read the Chaos reaction, never apply a second force or create fragments.
    static bool LostSection(UPrimitiveComponent* RootBody,bool Deck,const FVector& TorqueUE,
        const FVector& ForceUE,double ExtraNm,double ExtraN,double& Ratio,double SectionPa=0.)
    {
        if(!RootBody || !RootBody->GetOwner()) return true;
        const auto* State=RootBody->GetOwner()->FindComponentByClass<UMaterialStateComponent>();
        if(!State) return false;
        if(State->GetPhase()!=EMaterialPhase::Solid || State->Profile.SolidFraction<=0.f) return true;
        const double Strength=State->Profile.GetTensileStrengthPa();
        if(!(Strength>0.)) return false;
        const FVector Size=RootBody->CalcBounds(FTransform::Identity).BoxExtent*
            RootBody->GetComponentScale().GetAbs()*2.*PhysicalUnits::MPerCm;
        const double B=Deck?Size.X:Size.Y;
        const double H=Size.Z;
        if(B<=0 || H<=0) return false;
        const FVector Moment=RootBody->GetComponentQuat().UnrotateVector(TorqueUE)/PhysicalUnits::Cm2PerM2;
        const double Flat=FMath::Abs(Deck?Moment.X:Moment.Y);
        const double Edge=FMath::Abs(Moment.Z);
        const FVector Force=RootBody->GetComponentQuat().UnrotateVector(ForceUE)*PhysicalUnits::MPerCm;
        SmsNative::FRectangularLoad Load;
        Load.WidthM=B;
        Load.HeightM=H;
        Load.AxialN=Deck?Force.Y:Force.X;
        Load.TransverseN=std::hypot(Deck?Force.X:Force.Y,Force.Z)+ExtraN;
        Load.FlatNm=Flat+ExtraNm;
        Load.EdgeNm=Edge;
        Load.TwistNm=Deck?Moment.Y:Moment.X;
        Load.ThermalPa=State->GetThermalShockStressPa();
        Load.IndependentEstimatePa=SectionPa;
        SmsNative::FSectionStress Stress;
        if(!SmsNative::SmsSectionEnvelope(Load,Stress)) return false;
        const double Utilization=Stress.PeakPa/Strength;
        Ratio=FMath::Max(Ratio,Utilization);
        return Utilization>1.;
    }

    static const TCHAR* Slot = TEXT("TerraLab_Yard_v1");
    static UPrimitiveComponent* Root(AActor* A)
    {
        if (!IsValid(A) || A->IsHidden()) return nullptr;
        auto* P = Cast<UPrimitiveComponent>(A->GetRootComponent());
        return P && P->IsSimulatingPhysics() && P->IsCollisionEnabled() ? P : nullptr;
    }
}

bool APlayableLabDirector::WorkshopConnected() const
{
    if(!PlayableJoint::Root(YardDeck.Get()) || !PlayableJoint::Root(YardNorth.Get()) ||
       !PlayableJoint::Root(YardSouth.Get())) return false;
    int32 Mask=0;
    for(int32 I=0;I<2;++I)
    {
        auto* Joint=YardJoints[I].Get();
        if(Joint && Joint->ConstraintInstance.IsValidConstraintInstance() && !Joint->IsBroken())
            Mask|=1<<I;
    }
    // Same topology as the save partition. Compute the four SMS cases once.
    static const uint32 Connected=[]()
    {
        uint32 Bits=0;
        for(int32 M=0;M<4;++M)
        {
            const auto Labels=PlayableJoint::Partition(M);
            if(Labels.Num()==3 && Labels[0]==Labels[1] && Labels[0]==Labels[2]) Bits|=1u<<M;
        }
        return Bits;
    }();
    return (Connected & (1u<<Mask))!=0;
}

bool APlayableLabDirector::SetYardJoint(int32 Side, bool Connect)
{
    if (Side < 0 || Side > 1) return false;
    auto* Deck = PlayableJoint::Root(YardDeck.Get());
    auto* Block = PlayableJoint::Root(Side == 0 ? YardNorth.Get() : YardSouth.Get());
    auto* Joint = YardJoints[Side].Get();
    if (!Connect)
    {
        if (!Joint) return false;
        Joint->BreakConstraint();
        Joint->DestroyComponent();
        YardJoints[Side].Reset();
        if (Deck) Deck->WakeAllRigidBodies();
        if (Block) Block->WakeAllRigidBodies();
        UE_LOG(LogTemp, Display, TEXT("YARD_LINK side=%d linked=0"), Side);
        return true;
    }
    if (!Deck || !Block || Joint) return false;
    if(FTerraWorldFrame::Get(GetWorld()))
    {
        double Ratio=0.;
        if(PlayableJoint::LostSection(Deck,true,FVector::ZeroVector,FVector::ZeroVector,0.,0.,Ratio) ||
           PlayableJoint::LostSection(Block,false,FVector::ZeroVector,FVector::ZeroVector,0.,0.,Ratio)) return false;
    }
    // Alternating closest points on two convex timbers. Only join real neighbours.
    FVector A = Block->GetComponentLocation(), B;
    double Gap = 0.;
    for (int32 I=0; I<6; ++I)
    {
        if (Deck->GetClosestPointOnCollision(A, B) < 0.) return false;
        Gap = Block->GetClosestPointOnCollision(B, A);
        if (Gap < 0.) return false;
    }
    if (Gap > 3.) return false;
    Joint = NewObject<UPhysicsConstraintComponent>(this);
    Joint->SetWorldLocation((A+B)*.5);
    Joint->SetDisableCollision(true);
    Joint->SetLinearXLimit(LCM_Locked, 0.f);
    Joint->SetLinearYLimit(LCM_Locked, 0.f);
    Joint->SetLinearZLimit(LCM_Locked, 0.f);
    Joint->SetAngularSwing1Limit(ACM_Locked, 0.f);
    Joint->SetAngularSwing2Limit(ACM_Locked, 0.f);
    Joint->SetAngularTwistLimit(ACM_Locked, 0.f);
    Joint->RegisterComponent();
    Joint->SetConstrainedComponents(Deck, NAME_None, Block, NAME_None);
    if (!Joint->ConstraintInstance.IsValidConstraintInstance())
    {
        Joint->DestroyComponent();
        return false;
    }
    YardJoints[Side] = Joint;
    UE_LOG(LogTemp, Display, TEXT("YARD_LINK side=%d linked=1 gap=%.3f"), Side, Gap);
    return true;
}

void APlayableLabDirector::UpdateYardJoints()
{
    auto* Frame=FTerraWorldFrame::Get(GetWorld());
    auto* Links=Frame?Frame->Links.Get():nullptr;
    double ExtraNm=0.;
    double ExtraN[2]={0.,0.};
    if(Links)
    {
        Links->DeckLoadKg=Links->DeckUtilization=0.;
        Links->DeflectionMm=-1.;
        Links->DeckTensionPa=Links->DeckTidePa=Links->DeckLoadN=0.;
        FVector StockGravity(0.,0.,GetWorld()->GetGravityZ()*PhysicalUnits::MPerCm);
        if(const auto* DeckBody=PlayableJoint::Root(YardDeck.Get()); DeckBody &&
            (YardJoints[0].IsValid() || YardJoints[1].IsValid()))
        {
            // Differential acceleration at the two half-span mass centers.
            // Common acceleration cancels. No extra impulse is sent to Chaos.
            const auto Axis=DeckBody->GetComponentTransform().GetUnitAxis(EAxis::Y);
            const auto Center=DeckBody->GetCenterOfMass();
            const auto HalfSize=DeckBody->CalcBounds(FTransform::Identity).BoxExtent*
                DeckBody->GetComponentScale().GetAbs();
            const FVector Offset=Axis*(.5*HalfSize.Y);
            double Axial=0.;
            for(TActorIterator<AGravityWellActor> It(GetWorld());It;++It)
            {
                if(It->IsHidden()) continue;
                StockGravity+=It->BodyAccelerationAt(Center);
                Axial+=FVector::DotProduct(Axis,It->BodyAccelerationAt(Center+Offset)-
                    It->BodyAccelerationAt(Center-Offset));
            }
            const double Area=4.*HalfSize.X*HalfSize.Z/PhysicalUnits::Cm2PerM2;
            if(Area>0. && Axial>0.)
                Links->DeckTidePa=DeckBody->GetMass()*Axial/(4.*Area);
        }
        const int32 Cursor=Links->Workshop.Cursor;
        // The feed and reserved mold rest on the table. Packed stock is on the
        // floor, and cargo in transit already participates in carrier mass.
        const int32 Mold=Links->Workshop.CastIndex;
        const double FeedKg=Links->Cuts.IsValidIndex(Cursor) && Links->Workshop.HaulStage==3 ?
            Links->Cuts[Cursor].DustKg:0.;
        FVector MoldPos;
        const double MoldKg=Links->Cuts.IsValidIndex(Mold) && Mold<Cursor &&
            Links->LocateDust(Mold,nullptr,MoldPos) && YardDeck.IsValid() &&
            FVector::DistSquared(MoldPos,YardDeck->GetActorLocation())<=62500. ? Links->Cuts[Mold].DustKg:0.;
        if(FeedKg+MoldKg>0. && WorkshopConnected())
        {
            const FTransform Pose=PlayableJoint::Root(YardDeck.Get())->GetComponentTransform();
            const double North=Pose.InverseTransformPositionNoScale(YardNorth->GetActorLocation()).Y;
            const double South=Pose.InverseTransformPositionNoScale(YardSouth->GetActorLocation()).Y;
            const double Span=FMath::Abs(North-South);
            const double Kg=FeedKg+MoldKg;
            if(Span>1.e-3 && North*South<=0. && Kg>0. && FMath::IsFinite(Kg))
            {
                Links->DeckLoadKg=Kg;
                const double Weight=Kg*FMath::Max(0.,-FVector::DotProduct(StockGravity,Pose.GetUnitAxis(EAxis::Z)));
                Links->DeckLoadN=Weight;
                ExtraN[0]=Weight*FMath::Abs(South)/Span;
                ExtraN[1]=Weight*FMath::Abs(North)/Span;
                ExtraNm=ExtraN[0]*FMath::Abs(North)*PhysicalUnits::MPerCm;
                if(const auto* Mat=YardDeck->FindComponentByClass<UMaterialStateComponent>())
                {
                    if(!Links->DeckResponse) Links->DeckResponse=MakeShared<SmsNative::FSmsYardResponse>();
                    auto& Beam=*Links->DeckResponse;
                    const auto* Top=PlayableJoint::Root(YardDeck.Get());
                    const FVector Size=Top->CalcBounds(FTransform::Identity).BoxExtent*
                        Top->GetComponentScale().GetAbs()*2.*PhysicalUnits::MPerCm;
                    if(Beam.Resolve(Span*PhysicalUnits::MPerCm,Size.Z,Size.X,
                        Mat->Profile.GetYoungModulusPa(),FMath::Abs(North)/Span))
                    {
                        Links->DeflectionMm=1000.*Weight*Beam.DisplacementPerN;
                        Links->DeckTensionPa=Weight*Beam.TensionPaPerN;
                    }
                }
            }
        }
    }
    for (int32 I=0; I<2; ++I)
    {
        auto* Joint = YardJoints[I].Get();
        if(!Joint) continue;
        auto* Deck=PlayableJoint::Root(YardDeck.Get());
        auto* Support=PlayableJoint::Root(I==0?YardNorth.Get():YardSouth.Get());
        if(!Deck || !Support || !Joint->ConstraintInstance.IsValidConstraintInstance() || Joint->IsBroken())
        {
            SetYardJoint(I,false);
            continue;
        }
        if(!FTerraWorldFrame::Get(GetWorld())) continue;
        FVector Reaction=FVector::ZeroVector,Torque=FVector::ZeroVector;
        Joint->GetConstraintForce(Reaction,Torque);
        if(Torque.ContainsNaN() || Reaction.ContainsNaN()) continue;
        double Ratio=0.;
        const double SectionPa=Links?FMath::Max(Links->DeckTensionPa,Links->DeckTidePa):0.;
        const bool TopFailed=PlayableJoint::LostSection(Deck,true,Torque,Reaction,ExtraNm,ExtraN[I],Ratio,SectionPa);
        const bool BaseFailed=PlayableJoint::LostSection(Support,false,Torque,Reaction,0.,ExtraN[I],Ratio);
        if(Links) Links->DeckUtilization=FMath::Max(Links->DeckUtilization,Ratio);
        if(TopFailed || BaseFailed)
        {
            SetYardJoint(I,false);
            SetFeedback(TEXT("Опора потеряла прочность. Обработка остановлена."),FLinearColor::Yellow);
            UE_LOG(LogTemp,Display,TEXT("YARD_SUPPORT_LOSS side=%d utilization=%.6g"),I,Ratio);
        }
    }
}

void APlayableLabDirector::ToggleYardJoint()
{
    auto* Pawn = BoundPawn.Get();
    auto* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    if (!PC || !YardDeck.IsValid()) return;
    FVector Eye;
    FRotator View;
    PC->GetPlayerViewPoint(Eye, View);
    FHitResult Hit;
    FCollisionQueryParams Params;
    Params.AddIgnoredActor(Pawn);
    GetWorld()->LineTraceSingleByChannel(Hit, Eye, Eye+View.Vector()*650., ECC_Visibility, Params);
    int32 Side = INDEX_NONE;
    if (Hit.GetActor() && Hit.GetActor() == YardNorth.Get()) Side = 0;
    else if (Hit.GetActor() && Hit.GetActor() == YardSouth.Get()) Side = 1;
    else if (Hit.GetActor() == YardDeck.Get() && YardNorth.IsValid() && YardSouth.IsValid())
        Side = FVector::DistSquared(Hit.ImpactPoint, YardNorth->GetActorLocation()) <
            FVector::DistSquared(Hit.ImpactPoint, YardSouth->GetActorLocation()) ? 0 : 1;
    if (Side == INDEX_NONE)
    {
        SetFeedback(TEXT("T — наведи на опору или край доски"), FLinearColor::Yellow);
        return;
    }
    const bool Joining = !YardJoints[Side].IsValid();
    if (SetYardJoint(Side, Joining))
    {
        const int32 Links=(YardJoints[0].IsValid()?1:0) | (YardJoints[1].IsValid()?2:0);
        const auto Groups=PlayableJoint::Partition(Links);
        int32 Parts=0;
        for(int32 Group:Groups) if(Group==Groups[0]) ++Parts;
        SetFeedback(FString::Printf(TEXT("%s • В сборке %d/3 • T — крепление"),
            Joining?TEXT("Опора закреплена"):TEXT("Крепление снято"),Parts),FLinearColor::Green);
    }
    else SetFeedback(TEXT("Подведи опору к настилу вплотную"), FLinearColor::Yellow);
}

bool APlayableLabDirector::SaveYard()
{
    if (bYardLoadFailed || (!FTerraWorldFrame::Get(GetWorld()) &&
        !FParse::Param(FCommandLine::Get(), TEXT("TerraBuildYard")))) return false;
    UpdateYardJoints();
    auto* Save = NewObject<UPlayableYardSave>();
    Save->Version = 1;
    AActor* Parts[] = { YardDeck.Get(), YardNorth.Get(), YardSouth.Get() };
    for (int32 I=0; I<3; ++I)
    {
        if (!PlayableJoint::Root(Parts[I])) return false;
        auto& R = Save->Parts.AddDefaulted_GetRef();
        const FName Id(*FString::Printf(TEXT("Timber%d"), I));
        if (!ZoneBodyPersistence::SnapshotBody(Parts[I], Id, R)) return false;
        R.Role = EZoneBodyRole::Side;
        if (R.Parts.Num() != 1 || !ZoneBodyRestore::Validate(R)) return false;
    }
    Save->Links = (YardJoints[0].IsValid()?1:0) | (YardJoints[1].IsValid()?2:0);
    auto* Frame=FTerraWorldFrame::Get(GetWorld());
    if(Frame) Save->Partition=PlayableJoint::Partition(Save->Links);
    const bool Ok = Frame ? Frame->Put(FTerraWorldFrame::Yard,Save) : UGameplayStatics::SaveGameToSlot(Save, PlayableJoint::Slot, 0);
    UE_LOG(LogTemp, Display, TEXT("YARD_SAVE links=%d success=%d"), Save->Links, Ok);
    return Ok;
}

bool APlayableLabDirector::LoadYard()
{
    auto* Frame=FTerraWorldFrame::Get(GetWorld());
    if (Frame ? !Frame->Revision() : !UGameplayStatics::DoesSaveGameExist(PlayableJoint::Slot, 0)) return false;
    bYardLoadFailed = true;
    auto* Save = Cast<UPlayableYardSave>(Frame ? Frame->Read(FTerraWorldFrame::Yard) : UGameplayStatics::LoadGameFromSlot(PlayableJoint::Slot, 0));
    if (!Save || Save->Version != 1 || Save->Parts.Num()!=3 || Save->Links<0 || Save->Links>3) return false;
    TWeakObjectPtr<AActor>* Out[] = { &YardDeck, &YardNorth, &YardSouth };
    auto Abort = [&]()
    {
        for (int32 I=0; I<2; ++I) SetYardJoint(I, false);
        for (auto* P : Out)
        {
            if (P->IsValid()) P->Get()->Destroy();
            P->Reset();
        }
        UE_LOG(LogTemp, Warning, TEXT("YARD_RESTORE incomplete, slot protected"));
        return false;
    };
    for (int32 I=0; I<3; ++I)
    {
        const auto& R = Save->Parts[I];
        // A saved timber owns its catalog identity, including after catalog expansion.
        const auto* Wood = UMaterialLabFixture::FindDataById(R.MaterialId);
        if (R.BodyId != FName(*FString::Printf(TEXT("Timber%d"), I)) ||
            !Wood || Wood->MaterialType != EMaterialType::Wood ||
            R.Parts.Num()!=1 || R.Parts[0].MaterialId!=R.MaterialId ||
            R.Fields.Num()!=1 || R.Fields[0].Entries.Num()!=1 ||
            R.Fields[0].Entries[0].CatalogId!=R.MaterialId) return Abort();
        AActor* A = ZoneBodyRestore::SpawnYard(GetWorld(), R);
        *Out[I] = A;
        auto* P = PlayableJoint::Root(A);
        if (!P || !A->GetActorLocation().Equals(R.WorldXf.GetLocation(), .1)) return Abort();
        A->Tags.Remove(TEXT("MaterialLabSlicePiece"));
        A->Tags.Remove(TEXT("MaterialLabCompoundPiece"));
        A->Tags.AddUnique(TEXT("YardWood"));
        P->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
        P->CanCharacterStepUpOn = ECB_Yes;
    }
    for (int32 I=0; I<2; ++I)
        if ((Save->Links & (1<<I)) && !SetYardJoint(I, true)) return Abort();
    if(Frame && !Save->Partition.IsEmpty())
    {
        const int32 Actual=(YardJoints[0].IsValid()?1:0) | (YardJoints[1].IsValid()?2:0);
        if(PlayableJoint::Partition(Actual)!=Save->Partition) return Abort();
    }
    bYardLoadFailed = false;
    UE_LOG(LogTemp, Display, TEXT("YARD_RESTORE parts=3 links=%d"), Save->Links);
    return true;
}
