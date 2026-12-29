#include "GravityWellActor.h"
#include "AM/AMNumericalCore.h"
#include "World/TerraSystemsSave.h"
#include "Terrain/StTerrainLakeVolume.h"

#include "Components/PrimitiveComponent.h"
#include "Components/SceneComponent.h"
#include "ProceduralMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialStateComponent.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "RunePhysicsTypes.h"
#include "RunePhysicsComponent.h"
#include "Materials/FractureGC.h"

// Feature 6 (owner-approved): star/black hole spread a REAL temperature field into
// nearby bodies, scaled by resonance. The caster already passes RadiusCm =
// RunePhysicsTuning::CosmicRadiusUU(R) = 200 + 40*sqrt(R), so RadiusCm encodes R;
// rates normalise against the R10 baseline (~326uu). Unity-blob-safe RuneWellField*
// names (unique module-wide, no file-scope using-namespace).
static constexpr float RuneWellFieldStarHeatKPerS = 200.f;      // star flux baseline at R10
static constexpr float RuneWellFieldBlackHoleHeatKPerS = 400.f; // accretion flux baseline at R10

// Production pull fix (owner playtest BUG 2: "не подтягивает в точку колодца/звезды").
// Unity-blob-safe RuneWellPull* names. Three defects closed:
//  1) candidates were gathered ONCE at BeginPlay — bodies that start simulating
//     later (fracture debris) or move into reach were never pulled; re-gather
//     periodically while the well lives;
//  2) only ROOT primitives were considered — GC fragments and voxel debris cells
//     simulate on CHILD components under a scene root and were invisible to the
//     well; scan every simulating primitive of an in-reach actor;
//  3) Mu/r^2 alone falls below ground friction a few metres out (Gebo Mu=800:
//     800/20^2 = 2 m/s^2 < ~0.6g), so distant stones never slid; a minimum pull
//     acceleration keeps the well a real attractor everywhere inside its reach.
// Cosmic wells keep their resonance-scaled HEAT radius (RadiusCm, Feature 6 gate
// untouched) but the PULL reaches at least the plain-Gebo radius: a low-R star
// (200+40*sqrt(R) ~ 326uu) otherwise pulls nothing beyond its tiny sphere.
static constexpr float RuneWellPullMinRadiusCm = 4000.f;
static constexpr float RuneWellPullMinAccelMs2 = 12.f;
static constexpr float RuneWellPullRegatherSeconds = 0.5f;

// OWNER universal fracture: tidal stress is evaluated no closer than half a
// metre to the centre (1/dist^3 singularity guard); a body resting on the well
// reads a large but bounded stress instead of infinity.
static constexpr float RuneWellTidalMinDistM = 0.5f;

// LOG-44 cosmic: unity-blob-safe file-local helpers (RuneCosmic* names are unique
// module-wide). Colored dynamic material shared by the sphere and the token cube.
static UMaterialInstanceDynamic* RuneCosmicMakeMaterial(UObject* Outer, int32 CosmicKind)
{
    UMaterialInterface* Base = LoadObject<UMaterialInterface>(nullptr,
        TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (!Base)
    {
        return nullptr;
    }
    UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(Base, Outer);
    if (!Mat)
    {
        return nullptr;
    }
    const FLinearColor Color = (CosmicKind == 2)
        ? FLinearColor(0.f, 0.f, 0.f, 1.f)          // black hole: black
        : FLinearColor(1.f, 0.6f, 0.1f, 1.f);       // star: bright orange
    // BasicShapeMaterial exposes "Color"; "BaseColor" is a harmless fallback set.
    Mat->SetVectorParameterValue(TEXT("Color"), Color);
    Mat->SetVectorParameterValue(TEXT("BaseColor"), Color);
    if (CosmicKind == 1)
    {
        // No-ops if the base material lacks these scalars; bright color still reads.
        Mat->SetScalarParameterValue(TEXT("Emissive"), 4.f);
        Mat->SetScalarParameterValue(TEXT("Glow"), 4.f);
    }
    return Mat;
}

// LOG-44 cosmic: lasting material cube dropped when a cosmic well expires.
// Simulates physics with gravity so it falls to the ground and persists.
static void RuneCosmicDropToken(UWorld* World, const FVector& LocationCm, int32 CosmicKind)
{
    if (!World)
    {
        return;
    }
    UStaticMesh* CubeMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (!CubeMesh)
    {
        return;
    }
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AActor* Token = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform(LocationCm), Params);
    if (!Token)
    {
        return;
    }
    UStaticMeshComponent* Cube = NewObject<UStaticMeshComponent>(Token);
    Cube->SetStaticMesh(CubeMesh);
    Cube->SetRelativeScale3D(FVector(0.5f)); // 50cm cube
    Cube->SetCollisionProfileName(TEXT("PhysicsActor"));
    if (UMaterialInstanceDynamic* Mat = RuneCosmicMakeMaterial(Cube, CosmicKind))
    {
        Cube->SetMaterial(0, Mat);
    }
    Token->SetRootComponent(Cube);
    Cube->RegisterComponent();
    Cube->SetSimulatePhysics(true);
    Cube->SetEnableGravity(true);
}

AGravityWellActor::AGravityWellActor()
{
    PrimaryActorTick.bCanEverTick = true;
    USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
    SetRootComponent(Root);
    WellEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(TEXT("/Game/Free_Spells/VFX_Niagara/NS_Free_Spells_Aura_Mana.NS_Free_Spells_Aura_Mana")));
}

bool AGravityWellActor::CaptureWell(FTerraWellSave& Out) const
{
    Out.CenterCm=GetActorLocation();
    Out.RadiusCm=RadiusCm;
    Out.BaseMu=SpawnMu;
    Out.LifeS=LifetimeRemaining;
    Out.Kind=CosmicKind;
    Out.Effect=WellEffect.IsNull()?FString():WellEffect.ToSoftObjectPath().ToString();
    return Out.Valid();
}

AGravityWellActor* AGravityWellActor::SpawnWell(UWorld* World, const FVector& LocationCm,
    float RadiusCm, float Mu, float LifetimeSeconds, const FString& EffectPath, int32 CosmicKind)
{
    if (!World)
    {
        return nullptr;
    }
    AGravityWellActor* Well = World->SpawnActorDeferred<AGravityWellActor>(
        AGravityWellActor::StaticClass(), FTransform(LocationCm), nullptr, nullptr,
        ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
    if (!Well)
    {
        return nullptr;
    }
    Well->RadiusCm = RadiusCm;
    Well->SpawnMu = Well->Mu = Mu;
    Well->LifetimeRemaining = LifetimeSeconds;
    Well->CosmicKind = CosmicKind; // LOG-44 cosmic
    // Feature 6: resonance scaling for cosmic wells — higher R means stronger pull
    // AND stronger heat. Plain wells (kind 0) keep Mu/heat exactly as passed.
    if (CosmicKind > 0)
    {
        const float ResonanceScale = RadiusCm / RunePhysicsTuning::CosmicRadiusUU(10.f);
        Well->Mu = Mu * ResonanceScale;
        const float BaseHeatKPerS = (CosmicKind == 2)
            ? RuneWellFieldBlackHoleHeatKPerS
            : RuneWellFieldStarHeatKPerS;
        Well->FieldHeatPerSecond = BaseHeatKPerS * ResonanceScale;
    }
    if (!EffectPath.IsEmpty())
    {
        Well->WellEffect = TSoftObjectPtr<UNiagaraSystem>(FSoftObjectPath(EffectPath));
    }
    Well->FinishSpawning(FTransform(LocationCm));
    return Well;
}

// Gather simulating bodies within the pull reach by iteration (overlap queries
// are unreliable in transient worlds). The radial FController field repels for
// Mu>0, so the well pulls candidates directly toward its centre each tick
// instead. Runs at BeginPlay AND periodically from Tick (production fix: late
// simulators / movers). Every simulating primitive counts, not only the root:
// GC fragment actors and voxel debris carry a scene root with simulating
// children. Feature 6 heat targets keep the authored RadiusCm (not the pull
// reach) so the resonance-scaled temperature field is unchanged.
void AGravityWellActor::GatherCandidates()
{
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }
    const FVector Center = GetActorLocation();
    const float PullRadiusCm = FMath::Max(RadiusCm, RuneWellPullMinRadiusCm);
    // Drop stale weaks so the periodic re-gather stays bounded.
    Candidates.Reset();
    FieldTargets.Reset();
    int32 SimTotal = 0;
    for (TActorIterator<AActor> It(World); It; ++It)
    {
        AActor* Actor = *It;
        if (!Actor || Actor == this || Actor->IsHidden()) { continue; }
        const float DistCm = FVector::Dist(Actor->GetActorLocation(), Center);
        if (DistCm <= PullRadiusCm)
        {
            TInlineComponentArray<UPrimitiveComponent*> Prims;
            Actor->GetComponents<UPrimitiveComponent>(Prims);
            for (UPrimitiveComponent* Prim : Prims)
            {
                if (Prim && Prim->IsSimulatingPhysics())
                {
                    ++SimTotal;
                    // GetComponents enumerates the actor's owned component set once.
                    Candidates.Add(Prim);
                }
            }
        }
        // Feature 6: cosmic heat-field targets — ANY actor carrying material state
        // within the radius, static bodies included. Same bounded actor iteration
        // as the pull candidates; plain wells skip the component lookup entirely.
        if (CosmicKind > 0 && (DistCm <= RadiusCm || Actor->IsA<AStTerrainLakeVolume>())
            && Actor->FindComponentByClass<UMaterialStateComponent>())
        {
            FieldTargets.Add(Actor);
        }
    }
    UE_LOG(LogTemp, Display, TEXT("GRAVWELL candidates=%d simTotal=%d center=%s Mu=%.0f radius=%.0fcm pullRadius=%.0fcm fieldTargets=%d kind=%d"),
        Candidates.Num(), SimTotal, *Center.ToString(), Mu, RadiusCm, PullRadiusCm, FieldTargets.Num(), CosmicKind);
}

void AGravityWellActor::BeginPlay()
{
    Super::BeginPlay();
    UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }

    GatherCandidates();

    if (UNiagaraSystem* Sys = WellEffect.LoadSynchronous())
    {
        WellVFX = NewObject<UNiagaraComponent>(this);
        WellVFX->SetAsset(Sys);
        WellVFX->SetupAttachment(GetRootComponent());
        // Scale the aura to the well radius so the star/black-hole/well is clearly
        // visible (the authored Niagara asset is small by default).
        WellVFX->SetRelativeScale3D(FVector(FMath::Max(RadiusCm / 400.f, 2.f)));
        WellVFX->RegisterComponent();
        WellVFX->Activate(true);
    }

    // LOG-44 cosmic: explicit sphere manifest at the cast point — star glows
    // orange, black hole is black. Additive to the aura; never blocks physics.
    if (CosmicKind > 0)
    {
        if (UStaticMesh* SphereMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere")))
        {
            CosmicSphere = NewObject<UStaticMeshComponent>(this);
            CosmicSphere->SetStaticMesh(SphereMesh);
            CosmicSphere->SetupAttachment(GetRootComponent());
            CosmicSphere->SetRelativeScale3D(FVector(FMath::Max(RadiusCm / 100.f * 0.5f, 0.5f)));
            CosmicSphere->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            UMaterialInterface* CosmicMat = nullptr;
            if (CosmicKind == 1)
            {
                CosmicMat = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/Game/SangiusTerra/Materials/Visuals/MI_Lava_Magma.MI_Lava_Magma"));
            }
            if (!CosmicMat)
            {
                CosmicMat = RuneCosmicMakeMaterial(CosmicSphere, CosmicKind);
            }
            if (CosmicMat)
            {
                CosmicSphere->SetMaterial(0, CosmicMat);
            }
            CosmicSphere->RegisterComponent();
        }
        if (CosmicKind == 2)
        {
            if (UStaticMesh* DiskMesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder")))
            {
                UStaticMeshComponent* Disk = NewObject<UStaticMeshComponent>(this);
                Disk->SetStaticMesh(DiskMesh);
                Disk->SetupAttachment(GetRootComponent());
                const float DiskScale = FMath::Max(RadiusCm / 100.f * 1.5f, 1.f);
                Disk->SetRelativeScale3D(FVector(DiskScale, DiskScale, 0.05f));
                Disk->SetCollisionEnabled(ECollisionEnabled::NoCollision);
                if (UMaterialInterface* Lava = LoadObject<UMaterialInterface>(nullptr,
                    TEXT("/Game/SangiusTerra/Materials/Visuals/MI_Lava_Magma.MI_Lava_Magma")))
                {
                    Disk->SetMaterial(0, Lava);
                }
                AddInstanceComponent(Disk);
                Disk->RegisterComponent();
            }
        }
    }
}

FVector AGravityWellActor::BodyAccelerationAt(const FVector& PointCm) const
{
    const FVector Offset=GetActorLocation()-PointCm;
    const float Distance=Offset.Size();
    if(Distance<1.f || Distance>FMath::Max(RadiusCm,RuneWellPullMinRadiusCm)) return FVector::ZeroVector;
    const float R=Distance*.01f;
    return Offset.GetSafeNormal()*FMath::Max(Mu/FMath::Max(R*R,.25f),RuneWellPullMinAccelMs2);
}

void AGravityWellActor::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    // Production fix: re-gather while the well lives (late simulators, movers).
    RegatherAccumulator += DeltaSeconds;
    if (RegatherAccumulator >= RuneWellPullRegatherSeconds)
    {
        RegatherAccumulator = 0.f;
        GatherCandidates();
    }
    const FVector Center = GetActorLocation();
    for (const TWeakObjectPtr<UPrimitiveComponent>& Weak : Candidates)
    {
        UPrimitiveComponent* Prim = Weak.Get();
        if (!Prim || !Prim->IsSimulatingPhysics() || !Prim->GetOwner() || Prim->GetOwner()->IsHidden()) { continue; }
        const FVector ToCenter = Center - Prim->GetComponentLocation();
        const float DistCm = ToCenter.Size();
        if (DistCm < 1.f || DistCm > FMath::Max(RadiusCm, RuneWellPullMinRadiusCm)) { continue; }
        const float DistM = DistCm * 0.01f;
        // Use the same regularized field for rigid motion and section loads.
        const FVector DeltaVelocity = BodyAccelerationAt(Prim->GetComponentLocation())*(DeltaSeconds*100.f);
        // A single kick can move a small rigid body across a whole terrain triangle.
        // Keep CCD for its subsequent ballistic travel, even when it leaves this well.
        if ((Prim->IsA<UStaticMeshComponent>() || Prim->IsA<UProceduralMeshComponent>()) &&
            !Prim->BodyInstance.bUseCCD)
        {
            const double ReachCm = (Prim->GetPhysicsLinearVelocity() + DeltaVelocity).Size() * DeltaSeconds;
            if (ReachCm >= FMath::Max(1.0, double(Prim->Bounds.BoxExtent.GetMin())))
            {
                Prim->SetUseCCD(true);
            }
        }
        Prim->AddImpulse(DeltaVelocity, NAME_None, true);

        // OWNER universal fracture: TIDAL TEARING (resonance-scaled). The
        // differential gravity across the body is Δg = 2*Mu*R_body/dist^3;
        // over the body's own size and density that is a real tensile stress
        // σ = ρ·Δg·(2·R_body) = 4·ρ·Mu·R_body²/dist³ (Pa). Inside the authored
        // field radius (RadiusCm), a body whose tidal stress exceeds its
        // material strength tears through the PUBLIC fracture trigger — the
        // same backend as cut/impact/thermal, with T/Phase/Charge inheritance.
        // Mu and RadiusCm are resonance-scaled in SpawnWell (cosmic wells), so
        // higher R means a stronger, wider field that tears more; a low-R well
        // never reaches a body outside its small field. The trigger itself
        // guards creatures/phase/retired bodies and the fracture budget.
        if (DistCm <= RadiusCm)
        {
            if (AActor* BodyActor = Prim->GetOwner())
            {
                if (URunePhysicsComponent* BodyPhysics = BodyActor->FindComponentByClass<URunePhysicsComponent>())
                {
                    const float BodyRadiusM = Prim->Bounds.SphereRadius * RunePhysicsTuning::UEMetersPerCentimeter;
                    const auto* State = BodyActor->FindComponentByClass<UMaterialStateComponent>();
                    if (State && (State->GetPhase() != EMaterialPhase::Solid || State->Profile.SolidFraction <= 0.f)) continue;
                    const float DensityKgM3 = State && State->Profile.Density_kgm3 > 0.f
                        ? State->Profile.Density_kgm3 : BodyPhysics->GetProfile().DensityKgPerM3;
                    const float TidalDistM = FMath::Max(DistM, RuneWellTidalMinDistM);
                    const double Differential=AmNumerical::TidalDifferentialAccelF64(Mu,BodyRadiusM,TidalDistM);
                    const double Stress=2.*BodyRadiusM*DensityKgM3*Differential;
                    if(!FMath::IsFinite(Stress) || Stress>MAX_flt || Stress<0.) continue;
                    const float TidalStressPa=static_cast<float>(Stress);
                    const float TidalLoad = TidalStressPa * 1.0e-6f * FractureGC::FractureGCShockUnitsPerMPa;
                    if (BodyPhysics->ApplyFractureStress(TidalLoad, Prim->GetComponentLocation(), ToCenter.GetSafeNormal()))
                    {
                        UE_LOG(LogTemp, Display, TEXT("GRAVTIDAL tore %s stress=%.2fMPa load=%.1f dist=%.2fm Mu=%.0f"),
                            *BodyActor->GetName(), TidalStressPa * 1.0e-6f, TidalLoad, DistM, Mu);
                    }
                }
            }
        }
    }

    // Feature 6: cosmic heat field — star (1) heats by radiation, black hole (2)
    // heats by accretion; both inject REAL temperature into nearby material bodies
    // (static included). Rate is resonance-scaled in SpawnWell; linear falloff to
    // zero at RadiusCm. The physical pull above is unchanged and applies to both.
    if (CosmicKind > 0 && FieldHeatPerSecond > 0.f)
    {
        for (const TWeakObjectPtr<AActor>& WeakTarget : FieldTargets)
        {
            AActor* Target = WeakTarget.Get();
            if (!Target || Target->IsHidden()) { continue; }
            UMaterialStateComponent* Material = Target->FindComponentByClass<UMaterialStateComponent>();
            if (!Material) { continue; }
            if (auto* Lake = Cast<AStTerrainLakeVolume>(Target))
            {
                const auto* LakeClock = Target->FindComponentByClass<URunePhysicsComponent>();
                const float LakeRate = LakeClock ? RunePhysicsTuning::TimeRateClamp(LakeClock->GetStellarField().TimeRate) : 1.f;
                Lake->ApplyStellarHeat(Center, RadiusCm, FieldHeatPerSecond * DeltaSeconds * LakeRate);
                continue;
            }
            const float DistCm = FVector::Dist(Target->GetActorLocation(), Center);
            if (DistCm > RadiusCm) { continue; }
            const float Falloff = FMath::Max(0.f, 1.f - DistCm / FMath::Max(RadiusCm, 1.f));
            if (!Material->IsRegistered()) continue;
            const auto* Clock = Target->FindComponentByClass<URunePhysicsComponent>();
            const float Rate = Clock ? RunePhysicsTuning::TimeRateClamp(Clock->GetStellarField().TimeRate) : 1.f;
            const float DeltaK = FieldHeatPerSecond * Falloff * DeltaSeconds * Rate;
            if (DeltaK > 0.f)
            {
                const auto& Profile = Material->Profile;
                Material->ApplyHeatEnergy(Material->GetMassKg() * Profile.GetSpecificHeatForPhase(Profile.Phase) * DeltaK);
            }
        }
    }

    LifetimeRemaining -= DeltaSeconds;
    if (LifetimeRemaining <= 0.f)
    {
        // LOG-44 cosmic: the sphere dies with the well; its material cube token
        // drops at the cast point as the lasting visible result.
        if (CosmicKind > 0)
        {
            UE_LOG(LogTemp, Display, TEXT("COSMIC_END kind=%d center=%s"), CosmicKind, *Center.ToString());
            RuneCosmicDropToken(GetWorld(), Center, CosmicKind);
        }
        Destroy();
    }
}

void AGravityWellActor::EndPlay(const EEndPlayReason::Type Reason)
{
    Candidates.Empty();
    FieldTargets.Empty();
    Super::EndPlay(Reason);
}