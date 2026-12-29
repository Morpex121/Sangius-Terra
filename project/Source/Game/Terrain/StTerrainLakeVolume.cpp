#include "Terrain/StTerrainLakeVolume.h"
#include "World/TerraWorldFrame.h"
#include "Runes/RuneBuoyancyComponent.h"
#include "Runes/WaterSphNeighbors.h"
#include "Levels/ZoneBodyPersistence.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Levels/MaterialLabFixture.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Runes/RuneShallowWaterSubsystem.h"
#include "Runes/RunePhysicsWorldSubsystem.h"
#include "Runes/RunePhysicsComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Terrain/StTerrainZones.h"
#include "Misc/Paths.h"

AStTerrainLakeVolume::AStTerrainLakeVolume()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;

	WaterCollider = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("StTerrainLakeWater"));
	SetRootComponent(WaterCollider);
	WaterCollider->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	WaterCollider->SetGenerateOverlapEvents(true);
	WaterCollider->SetHiddenInGame(true);
}

void AStTerrainLakeVolume::StTerrainLakeConfigure(const StTerrain::FLakeDef& Lake)
{
	// CSV meters -> cm is converted HERE for the actor; the SPH side converts in
	// MakeLakeVolume. Same row, same numbers.
	constexpr double CmPerM = 100.0;
	StTerrainLakeCenterCm = FVector(Lake.CenterXM * CmPerM, Lake.CenterYM * CmPerM, 0.0);
	StTerrainLakeRadiusCm = static_cast<float>(Lake.RadiusM * CmPerM);
	StTerrainLakeBedCm = static_cast<float>(Lake.BedZM * CmPerM);
	StTerrainLakeSurfaceCm = static_cast<float>(Lake.SurfaceZM * CmPerM);
	const float DepthCm = StTerrainLakeSurfaceCm - StTerrainLakeBedCm;
	if (!WaterCollider || !(StTerrainLakeRadiusCm > 0.f) || !(DepthCm > 0.f))
	{
		return; // invalid geometry: no collider, never a clamped one
	}

	// Engine cylinder: 100 uu diameter and height; the lake row is the only scale.
	UStaticMesh* Cylinder = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	if (!Cylinder)
	{
		UE_LOG(LogTemp, Warning, TEXT("StTerrainLakeVolume: Cylinder mesh missing, no collider."));
		return;
	}
	WaterCollider->SetMobility(EComponentMobility::Movable);
	WaterCollider->SetStaticMesh(Cylinder);

	// Basin recipe FIRST (MaterialLabGameMode): a real Water MaterialState body,
	// then volume semantics - no sim, QueryOnly overlap, Visibility blocks casts.
	// The body is attached before scaling because AttachBody changes the bounds
	// the primitive reports; the scale below must converge on the same bounds
	// anyone measures afterwards.
	UMaterialLabFixture::AttachBody(this, FName(TEXT("Water")), true);
	WaterCollider->SetSimulatePhysics(false);
	WaterCollider->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	WaterCollider->SetCollisionResponseToAllChannels(ECR_Overlap);
	WaterCollider->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	WaterCollider->SetGenerateOverlapEvents(true);
	WaterCollider->SetHiddenInGame(true);

	// Converge on r x depth from the measured actor bounds (linear in scale).
	// The engine cylinder's nominal size is not trusted: 4 attempts at an
	// assumed base size all landed off the water column.
	FVector Scale = FVector::OneVector;
	WaterCollider->SetWorldScale3D(Scale);
	for (int32 Pass = 0; Pass < 3; ++Pass)
	{
		WaterCollider->UpdateBounds();
		FVector MeasuredOrigin = FVector::ZeroVector;
		FVector MeasuredExtent = FVector::ZeroVector;
		GetActorBounds(false, MeasuredOrigin, MeasuredExtent);
		if (MeasuredExtent.GetMin() <= KINDA_SMALL_NUMBER)
		{
			UE_LOG(LogTemp, Warning, TEXT("StTerrainLakeVolume: degenerate cylinder bounds, no scale."));
			return;
		}
		Scale.X *= static_cast<double>(StTerrainLakeRadiusCm) / MeasuredExtent.X;
		Scale.Y *= static_cast<double>(StTerrainLakeRadiusCm) / MeasuredExtent.Y;
		Scale.Z *= static_cast<double>(0.5f * DepthCm) / MeasuredExtent.Z;
		WaterCollider->SetWorldScale3D(Scale);
	}
	WaterCollider->UpdateBounds();

	// Pivot-agnostic placement: bounds min on the bed, bounds center on the row.
	FVector Origin = FVector::ZeroVector;
	FVector Extent = FVector::ZeroVector;
	GetActorBounds(false, Origin, Extent);
	FVector Location = GetActorLocation();
	Location.X += StTerrainLakeCenterCm.X - Origin.X;
	Location.Y += StTerrainLakeCenterCm.Y - Origin.Y;
	Location.Z += StTerrainLakeBedCm - (Origin.Z - Extent.Z);
	SetActorLocation(Location);
	LakeScale = Scale;
	LastPatchCm = Location;
    Tags.AddUnique(URuneBuoyancyComponent::WaterVolumeTag);
	if (auto* Presentation = FindComponentByClass<UMaterialStatePresentationComponent>())
	{
		Presentation->EnableWaterCastReaction();
		AddTickPrerequisiteComponent(Presentation);
	}

	// Render only. The shader trims the plane to the data radius; the hidden
	// cylinder remains the sole collision and water interaction component.
	UStaticMesh* Plane = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	UMaterialInterface* Lagoon = LoadObject<UMaterialInterface>(nullptr,
		TEXT("/Game/SangiusTerra/Materials/M_TerraLagoon.M_TerraLagoon"));
	if (Plane && Lagoon)
	{
		UStaticMeshComponent* Surface = NewObject<UStaticMeshComponent>(this, TEXT("TerraLagoonSurface"));
		LakeSurface = Surface;
		Surface->SetupAttachment(WaterCollider);
		// Fluid presentation rescales the parent after spawn. Keep the visual
		// at the lake row's world elevation even when that transform changes.
		Surface->SetAbsolute(true, true, true);
		Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Surface->SetGenerateOverlapEvents(false);
		Surface->SetCanEverAffectNavigation(false);
		Surface->SetCastShadow(false);
		// Draw above the translucent terrain water sections in every chunk.
		Surface->SetTranslucentSortPriority(2);
		Surface->SetStaticMesh(Plane);
		Surface->CreateDynamicMaterialInstance(0, Lagoon);
		Surface->RegisterComponent();
		Surface->SetWorldScale3D(FVector(StTerrainLakeRadiusCm / 50.f, StTerrainLakeRadiusCm / 50.f, 1.f));
		Surface->SetWorldLocation(FVector(StTerrainLakeCenterCm.X, StTerrainLakeCenterCm.Y, StTerrainLakeSurfaceCm));
	}

	// Honest lake mass (same source as the SPH REST volume): rho * pi * r^2 * depth.
	if (UMaterialStateComponent* State = FindComponentByClass<UMaterialStateComponent>())
	{
		State->MassKg = static_cast<float>(StTerrain::MakeLakeVolume(Lake).MassKg);
	}

	UE_LOG(LogTemp, Log,
		TEXT("StTerrainLakeVolume: lake %s volume actor at X %.1f Y %.1f Z %.1f..%.1f cm, r %.1f cm, QueryOnly overlap, Visibility block."),
		*Lake.Id, StTerrainLakeCenterCm.X, StTerrainLakeCenterCm.Y, StTerrainLakeBedCm,
		StTerrainLakeSurfaceCm, StTerrainLakeRadiusCm);
}

void AStTerrainLakeVolume::StTerrainLakeWakeBody(const FVector& PosCm, float SpeedCmS)
{
	UWorld* World = GetWorld();
	URuneShallowWaterSubsystem* Subsystem = URuneShallowWaterSubsystem::Get(World);
	if (!Subsystem)
	{
		return;
	}
	// GEN-2h wake reused: threshold, LOG-47 window, splash VFX and the LOCAL
	// ACTIVE patch all live in one place (no second mechanic here).
	StTerrain::WakeLakePatchFromBody(
		*Subsystem, PosCm, SpeedCmS, Subsystem->SphCore().Params.ActiveCapLocal);
	const auto& Core = Subsystem->SphCore();
	if (SpeedCmS >= Core.Params.WakeBodySpeedCmS && Core.GetVolume().Bounds.IsInside(PosCm))
	{
		PulseSurface(TEXT("ImpactXYT"), PosCm);
	}
}

void AStTerrainLakeVolume::PulseSurface(FName Parameter, const FVector& Point, bool bCooling)
{
	if (!LakeSurface || !GetWorld()) { return; }
	if (auto* MID = Cast<UMaterialInstanceDynamic>(LakeSurface->GetMaterial(0)))
	{
		const float Stamp = (GetWorld()->GetTimeSeconds() + 1.f) * (bCooling ? -1.f : 1.f);
		MID->SetVectorParameterValue(Parameter, FLinearColor(float(Point.X * .01), float(Point.Y * .01), Stamp, 1.f));
	}
}

bool AStTerrainLakeVolume::PrepareWaterStep(bool Frozen)
{
    // A material can cross a phase boundary between two fixed steps of one
    // batch. Reuse the same conservative freeze/thaw transfer as the contact pass.
    const auto* State=FindComponentByClass<UMaterialStateComponent>();
    if(!State || !WaterCollider) return false;
    const auto Phase=State->GetPhase();
    if(Phase!=EMaterialPhase::Solid && Phase!=EMaterialPhase::Liquid) return false;
    const bool Ice=Phase==EMaterialPhase::Solid;
    if(Ice==Frozen) return true;
    SyncLakePhase();
    auto* Bridge=URuneShallowWaterSubsystem::Get(GetWorld());
    return Bridge && Bridge->SphCore().GetVolume().bFrozen==Ice;
}

bool AStTerrainLakeVolume::SyncLakePhase()
{
	// Generic liquid presentation deforms its mesh. The lake query must
	// retain the CSV footprint after that component's tick.
	if (!WaterCollider->GetComponentScale().Equals(LakeScale))
	{
		WaterCollider->SetWorldScale3D(LakeScale);
	}
	auto* State = FindComponentByClass<UMaterialStateComponent>();
	auto* Bridge = URuneShallowWaterSubsystem::Get(GetWorld());
	if (!State || !Bridge) { return false; }
	auto& Core = Bridge->SphCore();
	const EMaterialPhase Phase = State->GetPhase();
	const bool bIce = Phase == EMaterialPhase::Solid;
	const bool bLiquid = Phase == EMaterialPhase::Liquid;
	if (bIce && !Core.GetVolume().bFrozen)
	{
		if (Core.ParticleCount() > 0) { LastPatchCm = Core.GetParticles()[0].Pos; }
		if (Bridge->DrainSphOnFreeze(State)<0)
		{
			UE_LOG(LogTemp,Error,TEXT("Lake freeze pending: retained mechanical state, retry on phase sync"));
			return false;
		}
	}
	if (bLiquid && Core.IceCells().IsEmpty() && Core.GetVolume().TemperatureK != State->Profile.Temperature_K)
	{
		WaterSph::FVolume Rest = Core.GetVolume();
		Rest.TemperatureK = State->Profile.Temperature_K;
		Core.SetLakeBulk(Rest);
	}
	if (bLiquid && Core.GetVolume().bFrozen)
	{
		if (Bridge->UndrainSphOnThaw(LastPatchCm, 300.f, State)<0)
		{
			UE_LOG(LogTemp,Error,TEXT("Lake thaw pending: retained mechanical state, retry on phase sync"));
			return false;
		}
	}
	if (bIce && WaterCollider->GetCollisionEnabled() != ECollisionEnabled::QueryAndPhysics)
	{
		WaterCollider->SetCollisionProfileName(TEXT("BlockAll"));
	}
	else if (!bIce && WaterCollider->GetCollisionEnabled() != ECollisionEnabled::QueryOnly)
	{
		WaterCollider->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		WaterCollider->SetCollisionResponseToAllChannels(ECR_Overlap);
		WaterCollider->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}
	if (WaterCollider->bHiddenInGame == bIce) { WaterCollider->SetHiddenInGame(!bIce); }
	if (LakeSurface && LakeSurface->IsVisible() != bLiquid) { LakeSurface->SetVisibility(bLiquid); }
	if (!bLiquid) { StTerrainLakeInsideBodies.Reset(); LakeHeatContacts.Reset(); }
	return bLiquid;
}

// Oriented quadrant integral for a circular shore intersecting a body AABB.
double AStTerrainLakeVolume::CylinderFraction(const FBox& Box,const FVector& Center,double Radius,double Bed,double Surface)
{
    if(!Box.IsValid || !(Radius>0.)) return 0.;
    const FVector D=Box.GetSize();
    const double Wet=FMath::Min(Box.Max.Z,Surface)-FMath::Max(Box.Min.Z,Bed);
    if(!(D.X>0. && D.Y>0. && D.Z>0. && Wet>0.)) return 0.;
    const FVector A=Box.Min-Center,B=Box.Max-Center;
    const double R2=Radius*Radius;
    if(FMath::Square(FMath::Clamp(0.,A.X,B.X))+FMath::Square(FMath::Clamp(0.,A.Y,B.Y))>=R2) return 0.;
    if(FMath::Max(A.X*A.X,B.X*B.X)+FMath::Max(A.Y*A.Y,B.Y*B.Y)<=R2) return Wet/D.Z;
    const auto Integral=[=](double X)
    {
        return .5*(X*FMath::Sqrt(FMath::Max(0.,R2-X*X))+R2*FMath::Asin(X/Radius));
    };
    const auto Area=[=](double X,double Y)
    {
        const double U=FMath::Min(Radius,FMath::Abs(X)),V=FMath::Min(Radius,FMath::Abs(Y));
        const double T=FMath::Min(U,FMath::Sqrt(FMath::Max(0.,R2-V*V)));
        return (X*Y<0.?-1.:1.)*(T*V+Integral(U)-Integral(T));
    };
    const double Cut=Area(B.X,B.Y)-Area(A.X,B.Y)-Area(B.X,A.Y)+Area(A.X,A.Y);
    return FMath::Clamp(Cut/(D.X*D.Y),0.,1.)*(Wet/D.Z);
}

void AStTerrainLakeVolume::BeginPlay()
{
    Super::BeginPlay();
    if(auto* Frame=FTerraWorldFrame::Get(GetWorld()))
        Frame->LakeBatch.BindUObject(this,&AStTerrainLakeVolume::AdvanceLakeContacts);
}

void AStTerrainLakeVolume::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if(!FTerraWorldFrame::Get(GetWorld()))
        AdvanceLakeContacts(CustomTimeDilation>0.f?DeltaSeconds/CustomTimeDilation:0.f);
}

void AStTerrainLakeVolume::AdvanceLakeContacts(float WorldDt)
{

	UWorld* World = GetWorld();
	const float DepthCm = StTerrainLakeSurfaceCm - StTerrainLakeBedCm;
	if (!World || !WaterCollider || !(StTerrainLakeRadiusCm > 0.f) || !(DepthCm > 0.f))
	{
		return;
	}

	const auto* LakeFrame=FTerraWorldFrame::Get(World);
    if(LakeFrame && !LakeFrame->CanSimulate()) return;
    if (!SyncLakePhase())
    {
        PendingLakeContacts.Reset();
        PendingImmersion.Reset();
        return;
    }

	FCollisionObjectQueryParams ObjectParams;
	ObjectParams.AddObjectTypesToQuery(ECC_Pawn);
	ObjectParams.AddObjectTypesToQuery(ECC_PhysicsBody);
	ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);

	FCollisionQueryParams QueryParams(FName(TEXT("StTerrainLakeVolumeOverlap")), false, this);
	QueryParams.AddIgnoredActor(this);

	const FVector QueryCenter(StTerrainLakeCenterCm.X, StTerrainLakeCenterCm.Y,
		StTerrainLakeBedCm + 0.5f * DepthCm);
	// UE5 has no cylinder query shape; the SPH lake boundary is an FBox anyway,
	// and the radial clamp below keeps the patch inside the round lake.
	TArray<FOverlapResult> Overlaps;
	World->OverlapMultiByObjectType(Overlaps, QueryCenter, FQuat::Identity, ObjectParams,
		FCollisionShape::MakeBox(FVector(StTerrainLakeRadiusCm, StTerrainLakeRadiusCm, 0.5f * DepthCm)),
		QueryParams);

	// Newly teleported procedural bodies can still be absent from the
	// Chaos scene query, and some use WorldStatic as their object type.
	// Merge only registered catalogue roots whose live bounds intersect
	// the water column. InsideNow below deduplicates all response paths.
	if (auto* Solver = World->GetSubsystem<URunePhysicsWorldSubsystem>())
	{
		const FBox Column = FBox::BuildAABB(QueryCenter, FVector(StTerrainLakeRadiusCm,
			StTerrainLakeRadiusCm, .5f*DepthCm));
		static const FName Tag(TEXT("RuneCatalogBody"));
		for (const auto& Entry : Solver->GetRegisteredComponents())
		{
			auto* P = Entry.Get();
			auto* Body = P ? P->GetOwner() : nullptr;
			if (!Body || Body->IsHidden() || !Body->ActorHasTag(Tag)) continue;
			auto* Root = Cast<UPrimitiveComponent>(Body->GetRootComponent());
			if (!Root || !Root->IsCollisionEnabled() || !Column.Intersect(Root->Bounds.GetBox())) continue;
			FOverlapResult& Extra = Overlaps.AddDefaulted_GetRef();
			Extra.Component = Root;
		}
	}
	const auto* Frame=LakeFrame;
    auto* Fluid=URuneShallowWaterSubsystem::Get(World);
    const bool Live=Frame && HasAuthority() && Fluid && Fluid->IsWorldSimulationActive();
    if(!Live) Fluid=nullptr;
    const double ContactBefore=Fluid?Fluid->SphCore().EntryDissipationJ():0.;
    TSet<TWeakObjectPtr<AActor>> InsideNow;
    // During this pass only velocities change. The first wake can populate
    // an empty patch. Avoid a grid for a single overlap or a small patch.
#if WITH_DEV_AUTOMATION_TESTS
    WaterSph::FNeighborProbe ContactProbe;
#endif
    TUniquePtr<WaterSph::FNeighborGrid> Grid;
    int32 Indexed=0;
    auto ContactGrid=[&]() -> WaterSph::FNeighborGrid*
    {
        if(!Fluid || Overlaps.Num()<2 || Fluid->SphCore().ParticleCount()<64) return nullptr;
        const auto& Cells=Fluid->SphCore().GetParticles();
        if(Indexed!=Cells.Num())
        {
            Grid=MakeUnique<WaterSph::FNeighborGrid>(Cells,false
#if WITH_DEV_AUTOMATION_TESTS
                ,ContactProbe
#endif
            );
            Indexed=Cells.Num();
        }
        return Grid.Get();
    };
	for (const FOverlapResult& Hit : Overlaps)
	{
		AActor* Other = Hit.GetComponent() ? Hit.GetComponent()->GetOwner() : Hit.GetActor();
		if (!Other || Other == this || InsideNow.Contains(Other))
		{
			continue;
		}
		UPrimitiveComponent* OtherComp = Hit.GetComponent();
        // Broad phase is a square. Do not wake or cool a body in a dry corner.
        if(OtherComp && WetFraction(OtherComp->Bounds.GetBox())<=0.) continue;
		float SpeedCmS = 0.f;
		if (OtherComp)
		{
			SpeedCmS = OtherComp->GetPhysicsLinearVelocity().Size();
		}
		SpeedCmS = FMath::Max(SpeedCmS, Other->GetVelocity().Size());
        InsideNow.Add(Other);
        FName ResumeId;
        if(!PendingImmersion.IsEmpty() || !PendingLakeContacts.IsEmpty() ||
            (Live && !bLakeEntriesPrimed && bHasImmersionSnapshot))
            ResumeId=ZoneBodyPersistence::ExchangeId(Other);
        if(!ResumeId.IsNone() && PendingImmersion.Remove(ResumeId))
            StTerrainLakeInsideBodies.Add(Other);
		if (Other->ActorHasTag(TEXT("RuneCatalogBody")) && !Other->IsHidden())
		{
			if(!PendingLakeContacts.IsEmpty())
            {
                FVector2D Saved;
                if(PendingLakeContacts.RemoveAndCopyValue(ResumeId,Saved))
                {
                    auto& Resume=LakeHeatContacts.FindOrAdd(Other);
                    Resume.Seconds=Saved.X;
                    Resume.FractionJ=Saved.Y;
                }
            }
            // Actor Tick already contains custom dilation. ExchangeLakeHeat
            // applies the pair clock once, starting from the world interval.
            ExchangeLakeHeat(Other, WorldDt);
            if(Live)
            {
                auto* Root=Cast<UPrimitiveComponent>(Other->GetRootComponent());
                if(IsValid(Root)) URuneBuoyancyComponent::ApplyLakeForces(Root,this,
                    static_cast<float>(WetFraction(Root->Bounds.GetBox())),WorldDt,
                    Fluid && StTerrainLakeInsideBodies.Contains(Other) ? &Fluid->SphCore() : nullptr,
                    StTerrainLakeInsideBodies.Contains(Other) ? ContactGrid() : nullptr);
            }
		}

		if (StTerrainLakeInsideBodies.Contains(Other))
		{
			continue; // still inside: contact began on an earlier tick
		}

		// Clamp the entry point into the water column so the patch is born inside
		// the volume even when the body's origin is still above the surface.
		FVector Pos=OtherComp ? OtherComp->Bounds.Origin : Other->GetActorLocation();
        if(OtherComp)
        {
            const FBox Bounds=OtherComp->Bounds.GetBox();
            // A fixed percentage inset can put the splash metres away from a shore impact.
            if(FVector::DistSquared2D(Pos,StTerrainLakeCenterCm)>=FMath::Square(double(StTerrainLakeRadiusCm)))
            {
                Pos.X=FMath::Clamp(StTerrainLakeCenterCm.X,Bounds.Min.X,Bounds.Max.X);
                Pos.Y=FMath::Clamp(StTerrainLakeCenterCm.Y,Bounds.Min.Y,Bounds.Max.Y);
            }
            Pos.Z=.5*(FMath::Max(Bounds.Min.Z,double(StTerrainLakeBedCm))+
                FMath::Min(Bounds.Max.Z,double(StTerrainLakeSurfaceCm)));
        }
        else Pos.Z=.5*(StTerrainLakeBedCm+StTerrainLakeSurfaceCm);
		if(Live && !bLakeEntriesPrimed && Frame->Revision()>0 &&
           (!bHasImmersionSnapshot || ResumeId.IsNone())) continue;
        StTerrainLakeWakeBody(Pos, SpeedCmS);
        auto* RootBody=Cast<UPrimitiveComponent>(Other->GetRootComponent());
        if(Fluid && IsValid(RootBody) && RootBody->IsSimulatingPhysics() && !Other->IsHidden() &&
           SpeedCmS>=Fluid->SphCore().Params.WakeImpactSpeedCmS)
        {
            FVector Reaction;
            if(Fluid->SphCore().CoupleEntry(RootBody->Bounds.GetBox(),RootBody->GetCenterOfMass(),
                RootBody->GetPhysicsLinearVelocity(),RootBody->GetMass(),Reaction,ContactGrid()))
                RootBody->AddImpulse(Reaction,NAME_None,false);
        }
	}
	for (auto It = LakeHeatContacts.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !InsideNow.Contains(It.Key())) { It.RemoveCurrent(); }
	}
	// The stationary reservoir receives the irreversible part of resolved
    // body-fluid exchange, never the reversible work or a previous frame.
    if(Fluid)
    {
        const double Lost=Fluid->SphCore().EntryDissipationJ()-ContactBefore;
        if(Lost>0. && FMath::IsFinite(ContactHeatCreditJ+Lost))
        {
            ContactHeatCreditJ+=Lost;
            BookReservoirHeat(Lost);
        }
    }
    PendingImmersion.Reset();
    PendingLakeContacts.Reset(); // do not replay a contact after an intervening dry frame
    if(Live) bLakeEntriesPrimed=true;
    StTerrainLakeInsideBodies = MoveTemp(InsideNow);
}

namespace StTerrain
{
	AStTerrainLakeVolume* SpawnLakeVolume(UWorld& World, const FLakeDef& Lake)
	{
		FActorSpawnParameters Params;
		Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AStTerrainLakeVolume* Volume = World.SpawnActor<AStTerrainLakeVolume>(
			FVector(Lake.CenterXM * 100.0, Lake.CenterYM * 100.0, Lake.BedZM * 100.0),
			FRotator::ZeroRotator, Params);
		if (!Volume)
		{
			return nullptr;
		}
		Volume->Tags.Add(FName(TEXT("TerraLake")));
		Volume->StTerrainLakeConfigure(Lake);

		// The volume owns the lake on the physics side: one REST body in the
		// facade's core (ApplyLakeToSubsystem is idempotent SetVolume/SetBoundary).
		if (URuneShallowWaterSubsystem* Subsystem = URuneShallowWaterSubsystem::Get(&World))
		{
			ApplyLakeToSubsystem(*Subsystem, Lake);
			Subsystem->PrepareLakeSplash();
            Subsystem->ReservoirClock=Volume->FindComponentByClass<URunePhysicsComponent>();
			if (auto* State = Volume->FindComponentByClass<UMaterialStateComponent>())
			{
				TArray<FZoneDef> Zones;
				FString Error;
				if (LoadZonesFromCsv(FPaths::ProjectDir() / TEXT("docs/data/world/zones.csv"), Zones, Error))
				{
					for (const FZoneDef& Zone : Zones)
					{
						if (Zone.Id != Lake.Id) { continue; }
						State->AmbientTemperatureK = Zone.TempK;
						State->SurfaceTemperatureK = State->CoreTemperatureK = Zone.TempK;
						State->Profile.Temperature_K = Zone.TempK;
						State->Profile.InternalEnergy_J = State->MassKg * State->Profile.EnthalpyJPerKgAtTemperature(Zone.TempK);
						State->ApplyHeatEnergy(0.f);
						break;
					}
				}
				Subsystem->RegisterPhaseSource(State);
				WaterSph::FVolume Rest = Subsystem->SphCore().GetVolume();
				Rest.TemperatureK = State->Profile.Temperature_K;
				Subsystem->SphCore().SetVolume(Rest);
			}
		}
		return Volume;
	}
}
