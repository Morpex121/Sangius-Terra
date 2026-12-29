#include "MaterialLabFixture.h"
#include "Central/TerraR3.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Data/MaterialData.h"
#include "Data/MaterialVisualResolver.h"
#include "Engine/GameInstance.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialStatePresentationComponent.h"
#include "Math/RandomStream.h"
#include "ProceduralMeshComponent.h"
#include "Runes/RuneActiveBodyBudget.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/SliceRouter.h"

namespace
{
	const TCHAR* MaterialLabCatalogPath = TEXT("/Game/SangiusTerra/Data/Materials");

	TArray<FAssetData> MaterialLabCatalogAssets()
	{
		FAssetRegistryModule& Module =
            FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));
		IAssetRegistry& Registry = Module.Get();
		if (!Registry.IsSearchAllAssets())
		{
			Registry.SearchAllAssets(true);
		}
		Registry.WaitForCompletion();
		TArray<FAssetData> Assets;
		Registry.GetAssetsByPath(FName(MaterialLabCatalogPath), Assets, true);
		return Assets;
	}

	UMaterialData* MaterialLabFindDataById(FName MaterialId)
	{
		if (MaterialId.IsNone()) { return nullptr; }
		// Avoid registry scans on every part and chip. No negative caching:
		// newly imported rows remain discoverable and GC can release assets.
		static TMap<FName, TWeakObjectPtr<UMaterialData>> ById;
		if (UMaterialData* Cached = ById.FindRef(MaterialId).Get())
		{
			if (Cached->MaterialId == MaterialId) { return Cached; }
		}
		// Index paths once. Do not retain 5000+ loaded data objects.
        static TMap<FName,FSoftObjectPath> Paths;
        auto Index=[](const TArray<FAssetData>& List)
        {
            for(const auto& Asset:List)
                if(Asset.AssetClassPath==UMaterialData::StaticClass()->GetClassPathName())
                    {
                    FString TaggedId;
                    const FName Key=Asset.GetTagValue(TEXT("MaterialId"),TaggedId) && !TaggedId.IsEmpty()
                        ? FName(*TaggedId):Asset.AssetName;
                    Paths.FindOrAdd(Key,Asset.GetSoftObjectPath());
                }
        };
        if(Paths.IsEmpty()) Index(MaterialLabCatalogAssets());
        if(const auto* Path=Paths.Find(MaterialId))
        {
            const FSoftObjectPath Copy=*Path;
            auto* Resolved=Cast<UMaterialData>(Copy.TryLoad());
            if(Resolved && Resolved->MaterialId==MaterialId)
            {
                ById.Add(MaterialId,Resolved);
                return Resolved;
            }
            Paths.Remove(MaterialId);
        }
        const TArray<FAssetData> Assets = MaterialLabCatalogAssets();
        Index(Assets);
		// Catalog assets normally use the row id as their asset name. Preserve
		// the lookup by actual MaterialId for renamed or sanitized packages.
		for (int32 Pass = 0; Pass < 2; ++Pass)
		{
			for (const FAssetData& Asset : Assets)
			{
				FString TaggedId;
                const bool Tagged=Asset.GetTagValue(TEXT("MaterialId"),TaggedId) && !TaggedId.IsEmpty();
                if(Tagged && FName(*TaggedId)!=MaterialId) continue;
                if (((Tagged || Asset.AssetName == MaterialId)) != (Pass == 0)
					|| Asset.GetClass() != UMaterialData::StaticClass()) { continue; }
				UMaterialData* Data = Cast<UMaterialData>(Asset.GetAsset());
				if (Data && Data->MaterialId == MaterialId)
				{
					Paths.Add(MaterialId,Asset.GetSoftObjectPath());
                    ById.Add(MaterialId, Data);
					return Data;
				}
			}
		}
		return nullptr;
	}

	UMaterialData* MaterialLabFindFirstWood()
	{
		// Registry enumeration order changes across independent game processes.
		auto Assets = MaterialLabCatalogAssets();
		Assets.Sort([](const FAssetData& A, const FAssetData& B)
		{
			return A.PackageName.LexicalLess(B.PackageName);
		});
		for (const FAssetData& Asset : Assets)
		{
			if (Asset.GetClass() != UMaterialData::StaticClass())
			{
				continue;
			}
			UMaterialData* Data = Cast<UMaterialData>(Asset.GetAsset());
			if (Data && Data->MaterialType == EMaterialType::Wood)
			{
				return Data;
			}
		}
		return nullptr;
	}

	UStaticMesh* MaterialLabShapeMesh(MaterialLab::EFixtureShape Shape)
	{
		const TCHAR* Path = (Shape == MaterialLab::EFixtureShape::Trunk)
			? TEXT("/Engine/BasicShapes/Cylinder.Cylinder")
			: TEXT("/Engine/BasicShapes/Cube.Cube");
		return Cast<UStaticMesh>(StaticLoadObject(UStaticMesh::StaticClass(), nullptr, Path));
	}
}

AActor* UMaterialLabFixture::SpawnBody(UWorld* World, const MaterialLab::FMaterialLabFixtureDesc& Desc)
{
	if (!World)
	{
		return nullptr;
	}
	UMaterialData* Data = MaterialLabFindDataById(Desc.MaterialId);
	UStaticMesh* Mesh = MaterialLabShapeMesh(Desc.Shape);
	if (!Data || !Mesh)
	{
		return nullptr;
	}

	const FRandomStream Random(Desc.Seed);
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Actor = World->SpawnActor<AActor>(Desc.Location,
		FRotator(0.f, Random.FRandRange(0.f, 360.f), 0.f), Params);
	if (!Actor)
	{
		return nullptr;
	}

	UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(Actor);
	Actor->SetRootComponent(MeshComp);
	MeshComp->SetStaticMesh(Mesh);
	MeshComp->SetWorldScale3D(FVector(Desc.SizeCm / 100.f));
	MeshComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	MeshComp->RegisterComponent();
	// Engine applied the spawn transform only to the native root; root was attached after spawn.
	Actor->SetActorLocation(Desc.Location);

	// Catalog visual (MI_ST_<Id> chain); the visual-mesh branch below overrides
	// slot 0 with the source bark for the trunk carrier.
	if (UMaterialInterface* CatalogVisual = UMaterialVisualResolver::Get().GetVisualMaterialForData(Data))
	{
		MeshComp->SetMaterial(0, CatalogVisual);
	}

	FMaterialProfile Profile = Data->ToProfile();
	// FIX-D pattern: catalog metals may carry BoilingPoint<=MeltingPoint (t_boil=0
	// trap); fall back to the canonical profile boiling point.
	if (Data->MaterialType == EMaterialType::Metal && Profile.BoilingPoint_K <= Profile.MeltingPoint_K)
	{
		Profile.BoilingPoint_K = MakeIronProfile().BoilingPoint_K;
	}

	const float SizeM = Desc.SizeCm * 0.01f;
	const float VolumeM3 = (Desc.Shape == MaterialLab::EFixtureShape::Trunk)
		? PI * FMath::Square(SizeM * 0.5f) * SizeM
		: SizeM * SizeM * SizeM;
	const float MassKg = FMath::Max(0.1f, Profile.Density_kgm3 * VolumeM3);

	UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Actor);
	Material->Profile = Profile;
	Material->MassKg = MassKg;
	Actor->AddInstanceComponent(Material);
	Material->RegisterComponent();

	UMaterialStatePresentationComponent* Presentation = NewObject<UMaterialStatePresentationComponent>(Actor);
	Actor->AddInstanceComponent(Presentation);
	Presentation->RegisterComponent();

	// LAB-LIVE: wake at spawn. SetSimLodTier(Near) alone cannot wake: the default
	// tier is already Near, so the coordinator's per-step assignment early-returns
	// and bAsleep stays true until a cast. MarkInteracted is the public wake seam.
	if (URunePhysicsComponent* Physics = URunePhysicsComponent::AddToActor(Actor, Data->MaterialType, 0.5f))
	{
		Physics->MarkInteracted();
	}

	// LAB-VISIBLE: collision BEFORE simulate - Chaos logs "Invalid Simulate Options"
	// and refuses the body when SetSimulatePhysics runs on incompatible collision.
	MeshComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	MeshComp->SetSimulatePhysics(true);
	// SimulatePhysics can reset the collision profile; re-assert QueryAndPhysics.
	MeshComp->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	if (UGameInstance* GI = World->GetGameInstance())
	{
		if (URuneActiveBodyBudget* Budget = GI->GetSubsystem<URuneActiveBodyBudget>())
		{
			Budget->TryActivate(MeshComp);
		}
	}

	Actor->Tags.Add(FName(TEXT("MaterialLabFixture")));
	return Actor;
}

TArray<AActor*> UMaterialLabFixture::SpawnWoodRow(UWorld* World, int32 N, float SpacingCm,
	const FString& VisualMeshPath, float TargetHeightCm)
{
	TArray<AActor*> Row;
	UMaterialData* Wood = MaterialLabFindFirstWood();
	if (!World || !Wood || N <= 0)
	{
		return Row;
	}
	for (int32 Index = 0; Index < N; ++Index)
	{
		MaterialLab::FMaterialLabFixtureDesc Desc;
		Desc.MaterialId = Wood->MaterialId;
		Desc.Shape = MaterialLab::EFixtureShape::Cube;
		Desc.SizeCm = 100.f;
		Desc.Location = FVector(SpacingCm * Index, 0.f, 100.f);
		Desc.Seed = Index;
		Desc.VisualMeshPath = VisualMeshPath;
		Desc.TargetHeightCm = TargetHeightCm;
		if (AActor* Body = SpawnBody(World, Desc))
		{
			Row.Add(Body);
		}
	}
	return Row;
}

UMaterialData* UMaterialLabFixture::FindDataById(FName MaterialId)
{
	return MaterialLabFindDataById(MaterialId);
}

FName UMaterialLabFixture::FirstWoodId()
{
	UMaterialData* Wood = MaterialLabFindFirstWood();
	return Wood ? Wood->MaterialId : NAME_None;
}

FName UMaterialLabFixture::FirstStoneId()
{
	for (const FAssetData& Asset : MaterialLabCatalogAssets())
	{
		if (Asset.GetClass() != UMaterialData::StaticClass())
		{
			continue;
		}
		UMaterialData* Data = Cast<UMaterialData>(Asset.GetAsset());
		if (Data && Data->MaterialType == EMaterialType::Stone)
		{
			return Data->MaterialId;
		}
	}
	return NAME_None;
}

AActor* UMaterialLabFixture::AttachTreeCompound(UStaticMeshComponent* Carrier, float HeightCm, FName WoodId)
{
	AActor* Owner = Carrier ? Carrier->GetOwner() : nullptr;
	if (!Owner || HeightCm <= 0.f)
	{
		return nullptr;
	}
	FName CrownId = WoodId;
	for (const TCHAR* Candidate : { TEXT("Leafcrown"), TEXT("Basaltpine") })
	{
		if (FindDataById(FName(Candidate)))
		{
			CrownId = FName(Candidate);
			break;
		}
	}
	// Built in cm with the root as origin, then expressed in carrier units (the
	// cylinder is 100 units tall, XY/Z scale differ).
	const FVector S = Carrier->GetComponentScale();
	if (S.GetAbsMin() <= KINDA_SMALL_NUMBER)
	{
		return nullptr;
	}
	CompoundGeometry::FCompound Local = CompoundGeometry::MakeTreeCompound(
		FVector(0.f, 0.f, -0.5f * HeightCm), HeightCm, WoodId, CrownId);
	for (CompoundGeometry::FCompoundPart& Part : Local.Parts)
	{
		for (FVector& V : Part.Poly.V)
		{
			V = FVector(V.X / S.X, V.Y / S.Y, V.Z / S.Z);
		}
	}
	SliceRouter::RegisterCompound(Owner, Local);
	UE_LOG(LogTemp, Display, TEXT("COMPOUND1 tree parts=%d height=%.1f crown=%s"),
		Local.Parts.Num(), HeightCm, *CrownId.ToString());
	return Owner;
}

AActor* UMaterialLabFixture::AttachBody(AActor* Visible, FName MaterialId, bool bSuppressFracture, bool bTrunkCarrier, bool bPlayableBasin, double FixedWaterM3, float FixedWaterK)
{
	if (!Visible)
	{
		return nullptr;
	}
	UMaterialData* Data = MaterialLabFindDataById(MaterialId);
	UPrimitiveComponent* Root = Cast<UPrimitiveComponent>(Visible->GetRootComponent());
	if (!Data || !Root)
	{
		return nullptr;
	}

	FMaterialProfile Profile = Data->ToProfile();
	if (Data->MaterialType == EMaterialType::Metal && Profile.BoilingPoint_K <= Profile.MeltingPoint_K)
	{
		Profile.BoilingPoint_K = MakeIronProfile().BoilingPoint_K;
	}
	if (bSuppressFracture)
	{
		Profile.FractureThreshold = 1.e12f;
	}

	FVector BoundsOrigin = FVector::ZeroVector;
	FVector BoundsExtent = FVector::ZeroVector;
	Visible->GetActorBounds(false, BoundsOrigin, BoundsExtent);
	const FVector ExtentM = BoundsExtent * 0.01f;
	const float VolumeM3 = FMath::Max(1.e-6f, 8.f * ExtentM.X * ExtentM.Y * ExtentM.Z);
    const bool FixedWater=FixedWaterM3!=0.;
    if(FixedWater)
    {
        if(bPlayableBasin || bTrunkCarrier || MaterialId!=TEXT("Water") ||
            !FMath::IsFinite(FixedWaterM3) || FixedWaterM3<=0. ||
            !(FixedWaterK>Profile.MeltingPoint_K && FixedWaterK<Profile.BoilingPoint_K)) return nullptr;
        Profile.Temperature_K=FixedWaterK;
        Profile.InternalEnergy_J=0.f;
    }
    const float MassKg = FixedWater ? float(FixedWaterM3*Profile.Density_kgm3) :
        bPlayableBasin ? 1.f : FMath::Max(0.1f, Profile.Density_kgm3 * VolumeM3);
    if ((bPlayableBasin || FixedWater) && !TerraR3::PrepareBasin(Profile, MassKg))
    {
        UE_LOG(LogTemp, Error, TEXT("R3_BASIN invalid catalog or enthalpy, registration refused"));
        return nullptr;
    }

    UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Visible);
	Material->Profile = Profile;
	Material->MassKg = MassKg;
	Visible->AddInstanceComponent(Material);
	Material->RegisterComponent();

	UMaterialStatePresentationComponent* Presentation = NewObject<UMaterialStatePresentationComponent>(Visible);
	Visible->AddInstanceComponent(Presentation);
	Presentation->RegisterComponent();

	if (URunePhysicsComponent* Physics = URunePhysicsComponent::AddToActor(Visible, Data->MaterialType, 0.5f))
	{
		if (bSuppressFracture)
		{
			FRunePhysicsProfile PhysProfile = Physics->GetProfile();
			PhysProfile.FractureThreshold = 1.e12f;
			Physics->SetProfile(PhysProfile);
		}
		Physics->MarkInteracted();
	}

	// Engine-shape samples (metals, wood float) wear the catalog MI; authored
	// meshes (tree bark, rock) keep their own materials.
	if (UStaticMeshComponent* MeshComp = Cast<UStaticMeshComponent>(Root))
	{
		if (MeshComp->GetStaticMesh() && MeshComp->GetStaticMesh()->GetPathName().StartsWith(TEXT("/Engine/BasicShapes/")))
		{
			if (UMaterialInterface* CatalogVisual = UMaterialVisualResolver::Get().GetVisualMaterialForData(Data))
			{
				MeshComp->SetMaterial(0, CatalogVisual);
			}
		}
	}

	else if (UProceduralMeshComponent* ProcComp = Cast<UProceduralMeshComponent>(Root))
	{
		if (UMaterialInterface* CatalogVisual = UMaterialVisualResolver::Get().GetVisualMaterialForData(Data))
		{
			ProcComp->SetMaterial(0, CatalogVisual);
		}
	}

	// LAB-STABLE: Movable BEFORE any mesh swap - a Static-mobility component does
	// not rebuild BodySetup on SetStaticMesh, leaving the carrier collision stale.
	Root->SetMobility(EComponentMobility::Movable);

    if(FixedWater)
    {
        Root->SetSimulatePhysics(false);
        Root->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
        Root->SetCollisionResponseToAllChannels(ECR_Overlap);
        Root->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
        Visible->Tags.AddUnique(TEXT("MaterialLabFixture"));
        if(auto* Rune=Visible->FindComponentByClass<URunePhysicsComponent>())
            Rune->ApplyContactHeatDelta(Profile.Temperature_K-Rune->GetTemperature());
        return Visible;
    }

	// Editor-placed actors are Static mobility; Movable was set above before the swap.
	// LAB-VISIBLE: collision BEFORE simulate (Invalid Simulate Options guard).
	Root->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Root->SetSimulatePhysics(true);
	Root->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	if (UGameInstance* GI = Visible->GetWorld()->GetGameInstance())
	{
		if (URuneActiveBodyBudget* Budget = GI->GetSubsystem<URuneActiveBodyBudget>())
		{
			Budget->TryActivate(Root);
		}
	}

	Visible->Tags.Add(FName(TEXT("MaterialLabFixture")));
	return Visible;
}