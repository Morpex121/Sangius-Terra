#include "Playable/PlayableLabDirector.h"
#include "Components/PrimitiveComponent.h"
#include "Data/MaterialData.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Levels/MaterialLabFixture.h"
#include "Levels/MaterialLabSliceBody.h"
#include "Materials/MaterialProfile.h"
#include "Runes/CompoundGeometry.h"

namespace PlayableYard
{
    static AActor* Timber(UWorld* World, const FVector& Center, const FVector& Size,
        FName Wood, const FMaterialProfile& Profile)
    {
        CompoundGeometry::FCompound Shape;
        auto& Part = Shape.Parts.AddDefaulted_GetRef();
        Part.MaterialId = Wood;
        // Two four-corner rings in the same winding as MakeFrustum.
        Part.Poly = CompoundGeometry::MakeFrustum(FVector::ZeroVector, FVector::UpVector, 1, 1, 1, 4);
        for (FVector& P : Part.Poly.V)
        {
            const FVector R = P.RotateAngleAxis(45., FVector::UpVector);
            P = Center + FVector(R.X > 0 ? .5 : -.5, R.Y > 0 ? .5 : -.5, R.Z - .5) * Size;
        }
        if (!SliceGeometry::IsWatertight(Part.Poly) ||
            !FMath::IsNearlyEqual(SliceGeometry::Volume(Part.Poly), Size.X * Size.Y * Size.Z, .01))
            return nullptr;
        auto& Field = Shape.Fields.AddDefaulted_GetRef();
        Field.Family = TEXT("Wood");
        Field.Origin = Center;
        Field.Axis = FVector::UpVector;
        Field.ScaleCm = 10.f;
        auto& E = Field.Entries.AddDefaulted_GetRef();
        E.CatalogId = Wood;
        E.Fraction = 1.f;
        E.Rho = Profile.Density_kgm3;
        E.Cp = Profile.HeatCapacity_JkgK;
        E.L = Profile.LatentHeatFusion_JPerKg;
        auto* A = MaterialLabSliceBody::SpawnCompoundPiece(World, Shape, 0.);
        if (A)
        {
            A->Tags.Remove(TEXT("MaterialLabSlicePiece"));
            A->Tags.Remove(TEXT("MaterialLabCompoundPiece"));
            A->Tags.Add(TEXT("YardWood"));
            A->Tags.Add(TEXT("RuneWorldThermalTarget"));
            A->Tags.Add(TEXT("RuneCatalogBody"));
            auto* P = CastChecked<UPrimitiveComponent>(A->GetRootComponent());
            P->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
            P->CanCharacterStepUpOn = ECB_Yes;
        }
        return A;
    }
}

void APlayableLabDirector::SpawnBuildYard()
{
    if (LoadYard() || bYardLoadFailed) return;
    const FName Wood = UMaterialLabFixture::FirstWoodId();
    auto* Data = UMaterialLabFixture::FindDataById(Wood);
    if (!Data) return;
    const auto Profile = Data->ToProfile();
    const float X = OriginCm.X - 980.f, Y = OriginCm.Y;
    const FVector Origin(X, Y, GroundZ(X,Y));
    const FVector Block(152, 40, 26);
    YardNorth = PlayableYard::Timber(GetWorld(), Origin + FVector(0,115,13.2), Block, Wood, Profile);
    YardSouth = PlayableYard::Timber(GetWorld(), Origin + FVector(0,-115,13.2), Block, Wood, Profile);
    YardDeck = PlayableYard::Timber(GetWorld(), Origin + FVector(0,0,32.5), FVector(128,320,12), Wood, Profile);
    if (!YardDeck.IsValid() || !YardSouth.IsValid() || !YardNorth.IsValid())
    {
        for (auto Weak : {YardDeck, YardSouth, YardNorth}) if (Weak.IsValid()) Weak->Destroy();
        UE_LOG(LogTemp, Warning, TEXT("YARD rejected incomplete timber set"));
        return;
    }
    UE_LOG(LogTemp, Display, TEXT("YARD ready center=%s deck=%s"), *Origin.ToString(), *YardDeck->GetName());
}

void APlayableLabDirector::TraceBuildYard()
{
    static const bool Probe = FParse::Param(FCommandLine::Get(), TEXT("TerraYardProbe"));
    if (!Probe || GFrameCounter % 10 || !BoundPawn.IsValid()) return;
    // Only the diagnostic route steers the camera. Never substitute a hit.
    if (YardNorth.IsValid() && FParse::Param(FCommandLine::Get(), TEXT("TerraYardAim")))
    {
        auto* PC = Cast<APlayerController>(BoundPawn->GetController());
        const FVector Block = YardNorth->GetActorLocation();
        if (PC && BoundPawn->GetActorLocation().X < Block.X - 350. && !HeldWood.IsValid())
        {
            FVector Eye;
            FRotator View;
            PC->GetPlayerViewPoint(Eye, View);
            const FVector Aim = YardNorth->GetActorTransform().TransformPosition(FVector(-76.,0.,0.));
            FHitResult Hit;
            FCollisionQueryParams Params;
            Params.AddIgnoredActor(BoundPawn.Get());
            GetWorld()->LineTraceSingleByChannel(Hit, Eye, Aim + (Aim-Eye).GetSafeNormal()*3., ECC_Visibility, Params);
            if (Hit.GetActor() == YardNorth.Get()) PC->SetControlRotation((Aim-Eye).Rotation());
            UE_LOG(LogTemp, Display, TEXT("YARD_AIM target=%s actual=%s point=%s"),
                *YardNorth->GetName(), *GetNameSafe(Hit.GetActor()), *Aim.ToString());
        }
    }
    // Maximum separating gap of the three rectangular solids (cm).
    auto Gap = [this](AActor* Support)
    {
        if (!IsValid(Support)) return 1.e6;
        const FTransform A = YardDeck->GetActorTransform(), B = Support->GetActorTransform();
        const FVector U[] = { A.GetUnitAxis(EAxis::X), A.GetUnitAxis(EAxis::Y), A.GetUnitAxis(EAxis::Z) };
        const FVector V[] = { B.GetUnitAxis(EAxis::X), B.GetUnitAxis(EAxis::Y), B.GetUnitAxis(EAxis::Z) };
        const FVector D = A.GetLocation()-B.GetLocation();
        const FVector AD = FVector(64,160,6) * A.GetScale3D().GetAbs();
        const FVector BD = FVector(76,20,13) * B.GetScale3D().GetAbs();
        double Sep = -1.e6;
        auto Project = [&](FVector N)
        {
            if (!N.Normalize()) return;
            double S = FMath::Abs(D | N);
            for (int32 I=0; I<3; ++I)
                S -= AD[I]*FMath::Abs(U[I] | N) + BD[I]*FMath::Abs(V[I] | N);
            Sep = FMath::Max(Sep, S);
        };
        for (auto X : U) { Project(X); for (auto Y : V) Project(X ^ Y); }
        for (auto Y : V) Project(Y);
        return Sep;
    };
    UE_LOG(LogTemp, Display, TEXT("YARD_GAP north=%.3f south=%.3f vz=%.2f"),
        Gap(YardNorth.Get()), Gap(YardSouth.Get()), YardDeck->GetVelocity().Z);
    auto* Base = BoundPawn->GetMovementBase();
    UE_LOG(LogTemp, Display, TEXT("YARD_STATE frame=%llu deck=(%s) north=(%s) south=(%s) pawn=(%s) onDeck=%d"),
        uint64(GFrameCounter), *YardDeck->GetActorLocation().ToString(),
        YardNorth.IsValid() ? *YardNorth->GetActorLocation().ToString() : TEXT("gone"),
        YardSouth.IsValid() ? *YardSouth->GetActorLocation().ToString() : TEXT("gone"),
        *BoundPawn->GetActorLocation().ToString(), Base && Base->GetOwner() == YardDeck.Get());
}
