#include "SangiusMatterLabGameMode.h"
#include "ProceduralMeshComponent.h"
#include "Components/SceneComponent.h"
#include "Components/InputComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/Engine.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInterface.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformMemory.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

ASangiusMatterLabGameMode::ASangiusMatterLabGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	HUDClass = ASangiusMatterLabHUD::StaticClass();
	PlayerControllerClass = ASangiusMatterLabPlayerController::StaticClass();
	DefaultPawnClass = nullptr;
}

void ASangiusMatterLabGameMode::BeginPlay()
{
	Super::BeginPlay();
	BuildStage();
	BuildFixture(0);
	bAutoDemo = FParse::Param(FCommandLine::Get(), TEXT("SPFAutoDemo"));
	BeforeShotPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/spf_runtime_before.png"));
	AfterShotPath = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Screenshots/spf_runtime_after_cut.png"));
	IFileManager::Get().MakeDirectory(*FPaths::GetPath(BeforeShotPath), true);
	CurrentStatus = TEXT("READY_FIXTURE_0");
	UE_LOG(LogTemp, Display, TEXT("SPF_LAB_BEGINPLAY stage_ready fixture=0 auto_demo=%d"), bAutoDemo ? 1 : 0);
	bBenchMode = FParse::Param(FCommandLine::Get(), TEXT("SPFBench"));
	bStabilityMode = FParse::Param(FCommandLine::Get(), TEXT("SPFStability"));
	bInjectCollisionFail = FParse::Param(FCommandLine::Get(), TEXT("SPFInjectCollisionFail"));
	FParse::Value(FCommandLine::Get(), TEXT("SPFStabilitySec="), StabilitySeconds);
	StabilityStartMemBytes = static_cast<double>(FPlatformMemory::GetStats().UsedPhysical);
	if (bInjectCollisionFail)
	{
		UE_LOG(LogTemp, Display, TEXT("SPF_LAB_NEG_CONTROL_COLLISION_FAIL armed=1"));
	}
	if (bBenchMode)
	{
		RunAdapterBenchmark();
	}
}

void ASangiusMatterLabGameMode::RunAdapterBenchmark()
{
	const std::unordered_set<std::string> Known = {"Water", "Copper", "Granite", "Quartz"};
	for (int32 FixtureIdx = 0; FixtureIdx < 5; ++FixtureIdx)
	{
		BuildFixture(FixtureIdx);
		spf::PlaneOperation Op;
		Op.OperationId = "bench_cut";
		Op.Point = {0.0, 0.0, 1.2};
		Op.Normal = {0.3, 0.4, 0.5};
		for (int32 Warm = 0; Warm < 5; ++Warm)
		{
			SangiusMatterAdapter::ExecuteConvexCut(CurrentSnapshot, Op, Known);
		}
		for (int32 Rep = 0; Rep < 30; ++Rep)
		{
			const double T0 = FPlatformTime::Seconds();
			const FSangiusCutOutput Out = SangiusMatterAdapter::ExecuteConvexCut(CurrentSnapshot, Op, Known);
			const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
			UE_LOG(LogTemp, Display, TEXT("SPF_BENCH_CUT fixture=%d rep=%d ms=%.6f ok=%d mass=%.6f"), FixtureIdx, Rep, Ms, Out.bOk ? 1 : 0, Out.Conservation.ChildMassSumKg);
		}
	}
	// Bounded body counts 1/10/100 within predeclared caps (kernel+adapter loop).
	for (int32 Bodies : {1, 10, 100})
	{
		spf::PlaneOperation Op;
		Op.OperationId = "bench_bodies";
		Op.Point = {0.0, 0.0, 1.2};
		Op.Normal = {0.3, 0.4, 0.5};
		for (int32 Warm = 0; Warm < 5; ++Warm) { for (int32 B = 0; B < Bodies; ++B) { SangiusMatterAdapter::ExecuteConvexCut(CurrentSnapshot, Op, Known); } }
		for (int32 Rep = 0; Rep < 30; ++Rep)
		{
			const double T0 = FPlatformTime::Seconds();
			for (int32 B = 0; B < Bodies; ++B) { SangiusMatterAdapter::ExecuteConvexCut(CurrentSnapshot, Op, Known); }
			const double Ms = (FPlatformTime::Seconds() - T0) * 1000.0;
			UE_LOG(LogTemp, Display, TEXT("SPF_BENCH_BODIES bodies=%d rep=%d ms=%.6f"), Bodies, Rep, Ms);
		}
	}
	// One publication/cook/readback timing capture.
	BuildFixture(0);
	const double TP0 = FPlatformTime::Seconds();
	ExecuteCut(1.2f);
	const double PublishMs = (FPlatformTime::Seconds() - TP0) * 1000.0;
	UE_LOG(LogTemp, Display, TEXT("SPF_BENCH_PUBLISH total_ms=%.6f fragments=%d status=%s"), PublishMs, FragmentMeshes.Num(), *CurrentStatus);
	// Frame timing capture in Tick (BenchMode).
	bAutoDemo = false;
	BenchFrameCount = 0;
	BenchStartFrame = 0;
}

bool ASangiusMatterLabGameMode::ValidatePublishState() const
{
	if (FragmentMeshes.Num() != LastOutput.Fragments.Num() || FragmentMeshes.Num() == 0)
	{
		return false;
	}
	for (int32 I = 0; I < FragmentMeshes.Num(); ++I)
	{
		UProceduralMeshComponent* PMC = FragmentMeshes[I];
		if (!PMC || !PMC->IsSimulatingPhysics() || PMC->GetMass() <= 0.0f)
		{
			return false;
		}
		const FVector COM = PMC->GetCenterOfMass();
		const FVector Vel = PMC->GetPhysicsLinearVelocity();
		if (!FMath::IsFinite(COM.X) || !FMath::IsFinite(COM.Y) || !FMath::IsFinite(COM.Z)
			|| !FMath::IsFinite(Vel.X) || !FMath::IsFinite(Vel.Y) || !FMath::IsFinite(Vel.Z))
		{
			return false;
		}
	}
	return true;
}

void ASangiusMatterLabGameMode::BuildStage()
{
	UWorld* W = GetWorld();
	if (!W)
	{
		return;
	}
	// Floor static mesh for controlled gravity/collision and visibility.
	if (AStaticMeshActor* Floor = W->SpawnActor<AStaticMeshActor>(FVector(50.0f, 0.0f, -60.0f), FRotator::ZeroRotator))
	{
		Floor->SetActorScale3D(FVector(10.0f, 10.0f, 0.2f));
		if (UStaticMeshComponent* SMC = Floor->GetStaticMeshComponent())
		{
			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (Cube) { SMC->SetStaticMesh(Cube); }
			SMC->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			SMC->SetCollisionProfileName(TEXT("BlockAll"));
		}
		UE_LOG(LogTemp, Display, TEXT("SPF_LAB_STAGE_FLOOR spawned"));
	}
	if (ADirectionalLight* Light = W->SpawnActor<ADirectionalLight>(FVector(0.0f, 0.0f, 400.0f), FRotator(-45.0f, 30.0f, 0.0f)))
	{
		if (ULightComponent* LC = Light->GetLightComponent())
		{
			LC->SetIntensity(8.0f);
		}
	}
	if (ASkyLight* Sky = W->SpawnActor<ASkyLight>(FVector::ZeroVector, FRotator::ZeroRotator))
	{
		if (USkyLightComponent* SLC = Sky->GetLightComponent())
		{
			SLC->SetIntensity(1.0f);
			SLC->RecaptureSky();
		}
	}
	const FVector CamLoc(240.0f, -320.0f, 200.0f);
	const FVector CamTarget(50.0f, 0.0f, 50.0f);
	if (ACameraActor* Cam = W->SpawnActor<ACameraActor>(CamLoc, FRotator::ZeroRotator))
	{
		Cam->SetActorLocationAndRotation(CamLoc, (CamTarget - CamLoc).Rotation());
		Cam->GetCameraComponent()->SetFieldOfView(55.0f);
		if (APlayerController* PC = W->GetFirstPlayerController())
		{
			PC->SetViewTargetWithBlend(Cam, 0.0f);
		}
	}
}

AActor* ASangiusMatterLabGameMode::SpawnMeshActor()
{
	AActor* A = GetWorld() ? GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity) : nullptr;
	if (!A) { return nullptr; }
	USceneComponent* Root = NewObject<USceneComponent>(A, TEXT("Root"));
	A->SetRootComponent(Root);
	Root->RegisterComponent();
	return A;
}

UProceduralMeshComponent* ASangiusMatterLabGameMode::CreateProcMesh(AActor* OwnerActor, const TArray<FVector>& Verts, const TArray<int32>& Tris, bool bCreateCollision)
{
	if (!OwnerActor) { return nullptr; }
	UProceduralMeshComponent* PMC = NewObject<UProceduralMeshComponent>(OwnerActor);
	PMC->SetupAttachment(OwnerActor->GetRootComponent());
	PMC->RegisterComponent();
	PMC->SetMobility(EComponentMobility::Movable);
	// ProceduralMesh default ComplexAsSimple cannot simulate in Chaos; use explicit simple convex collision.
	// Convex SPF fragments are convex by construction; non-convex optional fragments would need decomposition.
	PMC->bUseComplexAsSimpleCollision = false;
	TArray<FVector> Normals;
	TArray<FVector2D> UV0;
	TArray<FLinearColor> Colors;
	TArray<FProcMeshTangent> Tangents;
	PMC->CreateMeshSection_LinearColor(0, Verts, Tris, Normals, UV0, Colors, Tangents, false, false);
	if (bCreateCollision && !bInjectCollisionFail)
	{
		PMC->AddCollisionConvexMesh(Verts);
	}
	if (UMaterialInterface* Mat = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial")))
	{
		PMC->SetMaterial(0, Mat);
	}
	PMC->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	PMC->SetCollisionProfileName(TEXT("BlockAll"));
	return PMC;
}

void ASangiusMatterLabGameMode::DestroyCurrentActors()
{
	for (AActor* A : FragmentActors)
	{
		if (A) { A->Destroy(); }
	}
	FragmentActors.Reset();
	FragmentMeshes.Reset();
	if (ParentActor)
	{
		ParentActor->Destroy();
		ParentActor = nullptr;
		ParentMesh = nullptr;
	}
}

void ASangiusMatterLabGameMode::BuildFixture(int32 Index)
{
	DestroyCurrentActors();
	bool bOk = false;
	SelectedFixture = Index % 5;
	switch (SelectedFixture)
	{
	case 0: CurrentSnapshot = SangiusMatterAdapter::MakeBoxSnapshot(TEXT("lab_box"), TEXT("snap_box_0"), 0.0, 1.0, 0.0, 1.0, 0.0, 1.0, TEXT("Water"), 1000.0, bOk); break;
	case 1: CurrentSnapshot = SangiusMatterAdapter::MakePrismSnapshot(TEXT("lab_prism16"), TEXT("snap_prism16"), 16, 1.0, 0.0, 1.0, TEXT("Water"), 1000.0, bOk); break;
	case 2: CurrentSnapshot = SangiusMatterAdapter::MakePrismSnapshot(TEXT("lab_prism64"), TEXT("snap_prism64"), 64, 1.0, 0.0, 1.0, TEXT("Copper"), 8960.0, bOk); break;
	case 3: CurrentSnapshot = SangiusMatterAdapter::MakeTetraSnapshot(TEXT("lab_tetra"), TEXT("snap_tetra"), 1.0, TEXT("Water"), 1000.0, bOk); break;
	default: CurrentSnapshot = SangiusMatterAdapter::MakeBoxSnapshot(TEXT("lab_oblique"), TEXT("snap_oblique"), 0.0, 2.0, 0.0, 1.0, 0.0, 1.0, TEXT("Copper"), 8960.0, bOk); break;
	}
	CurrentSnapshot.LinearVelocity = {0.3, 0.0, 0.05};
	CurrentSnapshot.AngularVelocity = {0.0, 0.0, 1.2};
	CurrentMesh = CurrentSnapshot.Geometry;
	CutCount = 0;
	LastOutput = FSangiusCutOutput();
	LastError.Reset();
	bParentVisible = true;
	if (bOk)
	{
		ParentActor = SpawnMeshActor();
		TArray<FVector> Verts;
		for (const spf::Vec3& V : CurrentMesh.Vertices) { Verts.Add(SangiusMatterAdapter::SpfMetersToUeCm(V)); }
		TArray<int32> Tris;
		for (const auto& T : CurrentMesh.Faces) { Tris.Add(T[0]); Tris.Add(T[1]); Tris.Add(T[2]); }
		if (ParentActor)
		{
			ParentMesh = CreateProcMesh(ParentActor, Verts, Tris, true);
		}
		CurrentStatus = (ParentMesh && ParentMesh->GetNumSections() > 0) ? FString::Printf(TEXT("FIXTURE_%d_READY"), SelectedFixture) : TEXT("REFUSED_PARENT_PUBLISH");
		UE_LOG(LogTemp, Display, TEXT("SPF_LAB_PARENT_PUBLISHED fixture=%d status=%s verts=%d tris=%d"), SelectedFixture, *CurrentStatus, Verts.Num(), Tris.Num() / 3);
	}
	else
	{
		CurrentStatus = TEXT("REFUSED_FIXTURE_BUILD");
	}
}

void ASangiusMatterLabGameMode::LogFragmentReadback(int32 Index, const FSangiusFragmentView& F, UProceduralMeshComponent* PMC, bool bSimulating) const
{
	if (!PMC) { return; }
	const float UeMass = PMC->GetMass();
	const FVector UeCOM = PMC->GetCenterOfMass();
	const FVector UeInertia = PMC->GetInertiaTensor();
	UE_LOG(LogTemp, Display,
		TEXT("SPF_LAB_FRAGMENT index=%d id=%s spf_mass=%.6f ue_mass=%.6f spf_com_cm=(%.3f,%.3f,%.3f) ue_com_cm=(%.3f,%.3f,%.3f) spf_inertia_diag_kgcm2=(%.1f,%.1f,%.1f) ue_inertia_kgcm2=(%.1f,%.1f,%.1f) sim=%d"),
		Index, *F.ChildId, F.MassKg, UeMass,
		F.CenterOfMassCm.X, F.CenterOfMassCm.Y, F.CenterOfMassCm.Z,
		UeCOM.X, UeCOM.Y, UeCOM.Z,
		F.InertiaUeKgCm2[0][0], F.InertiaUeKgCm2[1][1], F.InertiaUeKgCm2[2][2],
		UeInertia.X, UeInertia.Y, UeInertia.Z, bSimulating ? 1 : 0);
}

void ASangiusMatterLabGameMode::LogTelemetrySnapshot(const TCHAR* Tag) const
{
	double TotalUeMass = 0.0;
	int32 SimCount = 0;
	for (int32 I = 0; I < FragmentActors.Num() && I < FragmentMeshes.Num(); ++I)
	{
		UProceduralMeshComponent* PMC = FragmentMeshes[I];
		if (!PMC) { continue; }
		TotalUeMass += PMC->GetMass();
		if (PMC->IsSimulatingPhysics()) { ++SimCount; }
		const FVector Loc = PMC->GetComponentLocation();
		const FVector Vel = PMC->GetPhysicsLinearVelocity();
		const bool bFinite = FMath::IsFinite(Loc.X) && FMath::IsFinite(Loc.Y) && FMath::IsFinite(Loc.Z) && FMath::IsFinite(Vel.X) && FMath::IsFinite(Vel.Y) && FMath::IsFinite(Vel.Z);
		UE_LOG(LogTemp, Display, TEXT("SPF_LAB_TELEMETRY tag=%s index=%d mass=%.6f loc_cm=(%.3f,%.3f,%.3f) vel_cm_s=(%.3f,%.3f,%.3f) finite=%d"),
			Tag, I, PMC->GetMass(), Loc.X, Loc.Y, Loc.Z, Vel.X, Vel.Y, Vel.Z, bFinite ? 1 : 0);
	}
	UE_LOG(LogTemp, Display, TEXT("SPF_LAB_TELEMETRY_SUMMARY tag=%s fragments=%d telesim=%d total_ue_mass=%.6f spf_child_mass=%.6f"),
		Tag, FragmentActors.Num(), SimCount, TotalUeMass, LastOutput.Conservation.ChildMassSumKg);
}

void ASangiusMatterLabGameMode::SelectNextFixture()
{
	ResetLab();
	BuildFixture(SelectedFixture + 1);
	UE_LOG(LogTemp, Display, TEXT("SPF_LAB_NEXT fixture=%d status=%s"), SelectedFixture, *CurrentStatus);
}

void ASangiusMatterLabGameMode::ExecuteCut(float PlaneOffset)
{
	if (!bParentVisible && FragmentActors.Num() > 0)
	{
		CurrentStatus = TEXT("REFUSED_ALREADY_CUT_USE_RESET");
		UE_LOG(LogTemp, Display, TEXT("SPF_LAB_CUT status=%s"), *CurrentStatus);
		return;
	}
	spf::PlaneOperation Op;
	Op.OperationId = TCHAR_TO_UTF8(*FString::Printf(TEXT("lab_cut_%d"), ++CutCount));
	Op.Point = {0.0, 0.0, static_cast<double>(PlaneOffset)};
	Op.Normal = {0.3, 0.4, 0.5};
	Op.bHasKerf = false;
	Op.KerfM = 0.0;
	const double T0 = FPlatformTime::Seconds();
	LastOutput = SangiusMatterAdapter::ExecuteConvexCut(CurrentSnapshot, Op, {"Water", "Copper", "Granite", "Quartz"});
	LastCutMs = (FPlatformTime::Seconds() - T0) * 1000.0;
	if (!LastOutput.bOk)
	{
		// Failed cut: leave parent/snapshot/ledger/visible/collision state unchanged.
		CurrentStatus = FString::Printf(TEXT("REFUSED %s %s"), *LastOutput.Status.ReasonCode, *LastOutput.Status.ReasonMessage);
		UE_LOG(LogTemp, Display, TEXT("SPF_LAB_CUT_REFUSED fixture=%d reason=%s status=%s"), SelectedFixture, *LastOutput.Status.ReasonCode, *CurrentStatus);
		return;
	}
	// Stage fragments first; any failure cleans up staged actors and preserves parent.
	TArray<AActor*> StagedActors;
	TArray<UProceduralMeshComponent*> StagedMeshes;
	bool bPublishOk = true;
	for (int32 I = 0; I < LastOutput.Fragments.Num(); ++I)
	{
		const FSangiusFragmentView& F = LastOutput.Fragments[I];
		AActor* A = SpawnMeshActor();
		UProceduralMeshComponent* PMC = A ? CreateProcMesh(A, F.VerticesCm, F.Triangles, true) : nullptr;
		if (!A || !PMC || PMC->GetNumSections() <= 0)
		{
			bPublishOk = false;
			if (A) { A->Destroy(); }
			break;
		}
		StagedActors.Add(A);
		StagedMeshes.Add(PMC);
	}
	if (!bPublishOk)
	{
		for (AActor* A : StagedActors) { if (A) { A->Destroy(); } }
		CurrentStatus = TEXT("REFUSED_PUBLISH_FAILED_PARENT_UNCHANGED");
		LastError = CurrentStatus;
		UE_LOG(LogTemp, Error, TEXT("SPF_LAB_PUBLISH_FAILED fixture=%d parent_unchanged=1"), SelectedFixture);
		return;
	}
	// Successful visual/collision component creation: configure physics and read back actual Chaos values.
	TArray<TObjectPtr<AActor>> TmpActors;
	TArray<TObjectPtr<UProceduralMeshComponent>> TmpMeshes;
	for (AActor* A : StagedActors) { TmpActors.Add(A); }
	for (UProceduralMeshComponent* PMC : StagedMeshes) { TmpMeshes.Add(PMC); }
	for (int32 I = 0; I < StagedMeshes.Num(); ++I)
	{
		UProceduralMeshComponent* PMC = StagedMeshes[I];
		const FSangiusFragmentView& F = LastOutput.Fragments[I];
		PMC->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		PMC->SetCollisionProfileName(TEXT("BlockAll"));
		PMC->SetSimulatePhysics(true);
		PMC->SetEnableGravity(true);
		PMC->SetMassOverrideInKg(NAME_None, static_cast<float>(F.MassKg), true);
		const FVector BaseCOM = PMC->GetCenterOfMass();
		PMC->SetCenterOfMass(F.CenterOfMassCm - BaseCOM);
		PMC->SetPhysicsLinearVelocity(F.LinearVelocityCmS, false);
		PMC->SetPhysicsAngularVelocityInRadians(F.AngularVelocityRadS, false);
		LogFragmentReadback(I, F, PMC, PMC->IsSimulatingPhysics());
	}
	// Atomic guard: if any staged component failed collision/physics publication, clean up and preserve parent.
	FragmentActors = MoveTemp(TmpActors);
	FragmentMeshes = MoveTemp(TmpMeshes);
	const bool bPublishStateOk = ValidatePublishState();
	if (!bPublishStateOk)
	{
		for (AActor* A : FragmentActors) { if (A) { A->Destroy(); } }
		FragmentActors.Reset();
		FragmentMeshes.Reset();
		CurrentStatus = TEXT("REFUSED_COLLISION_OR_PUBLISH_FAILED_PARENT_UNCHANGED");
		LastError = CurrentStatus;
		UE_LOG(LogTemp, Error, TEXT("SPF_LAB_PUBLISH_FAILED fixture=%d reason=collision_or_sim_validation parent_unchanged=1 inject_collision_fail=%d"), SelectedFixture, bInjectCollisionFail ? 1 : 0);
		return;
	}
	if (ParentActor)
	{
		ParentActor->SetActorHiddenInGame(true);
		ParentActor->SetActorEnableCollision(false);
	}
	bParentVisible = false;
	CurrentStatus = FString::Printf(TEXT("PARTITION_OK fragments=%d M=%.6fkg E=%.6fJ time=%.3fms compensation=%.1fJ law=%s"),
		LastOutput.Fragments.Num(), LastOutput.Conservation.ChildMassSumKg, LastOutput.Conservation.ChildInternalEnergySumJ,
		LastCutMs, LastOutput.Conservation.CompensationJ, *LastOutput.Conservation.PhysicalCuttingLaw);
	UE_LOG(LogTemp, Display, TEXT("SPF_LAB_CUT_PUBLISHED fixture=%d fragments=%d spf_mass=%.6f spf_energy=%.6f time_ms=%.4f compensation_J=%.3f law=%s"),
		SelectedFixture, LastOutput.Fragments.Num(), LastOutput.Conservation.ChildMassSumKg, LastOutput.Conservation.ChildInternalEnergySumJ,
		LastCutMs, LastOutput.Conservation.CompensationJ, *LastOutput.Conservation.PhysicalCuttingLaw);
	LogTelemetrySnapshot(TEXT("post_cut_initial"));
}

void ASangiusMatterLabGameMode::ResetLab()
{
	DestroyCurrentActors();
	BuildFixture(SelectedFixture);
	CurrentStatus = TEXT("RESET_OK");
	UE_LOG(LogTemp, Display, TEXT("SPF_LAB_RESET fixture=%d"), SelectedFixture);
}

void ASangiusMatterLabGameMode::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (bBenchMode)
	{
		++BenchFrameCount;
		UE_LOG(LogTemp, Display, TEXT("SPF_BENCH_FRAME index=%d delta_ms=%.6f"), BenchFrameCount, DeltaSeconds * 1000.0);
		if (BenchFrameCount >= BenchFrameTarget)
		{
			const FPlatformMemoryStats Mem = FPlatformMemory::GetStats();
			UE_LOG(LogTemp, Display, TEXT("SPF_BENCH_DONE frames=%d mem_used_mb=%.3f mem_peak_mb=%.3f"), BenchFrameCount,
				Mem.UsedPhysical / (1024.0 * 1024.0), Mem.PeakUsedPhysical / (1024.0 * 1024.0));
			FPlatformMisc::RequestExit(false);
		}
		return;
	}
	if (bStabilityMode)
	{
		StabilityElapsed += DeltaSeconds;
		if (StabilityElapsed >= 1.0f)
		{
			StabilityElapsed = 0.0f;
			++StabilityCycles;
			// Repeated cut/reset/teardown on current fixture; tracks actor/ledger counts and memory trend.
			ResetLab();
			ExecuteCut(1.2f);
			LogTelemetrySnapshot(TEXT("stability_cycle"));
			const FPlatformMemoryStats Mem = FPlatformMemory::GetStats();
			UE_LOG(LogTemp, Display, TEXT("SPF_STABILITY cycle=%d fragments=%d used_mb=%.3f peak_mb=%.3f status=%s"),
				StabilityCycles, FragmentActors.Num(), Mem.UsedPhysical / (1024.0 * 1024.0), Mem.PeakUsedPhysical / (1024.0 * 1024.0), *CurrentStatus);
			if (static_cast<float>(StabilityCycles) >= StabilitySeconds)
			{
				const FPlatformMemoryStats EndMem = FPlatformMemory::GetStats();
				UE_LOG(LogTemp, Display, TEXT("SPF_STABILITY_DONE cycles=%d start_used_bytes=%.0f end_used_bytes=%.0f end_peak_bytes=%.0f fragments=%d"),
					StabilityCycles, StabilityStartMemBytes, static_cast<double>(EndMem.UsedPhysical), static_cast<double>(EndMem.PeakUsedPhysical), FragmentActors.Num());
				FPlatformMisc::RequestExit(false);
			}
		}
		return;
	}
	if (!bAutoDemo)
	{
		return;
	}
	AutoTime += DeltaSeconds;
	if (AutoStage == 0 && AutoTime >= 1.5f)
	{
		FScreenshotRequest::RequestScreenshot(BeforeShotPath, false, false);
		UE_LOG(LogTemp, Display, TEXT("SPF_LAB_AUTO_SCREENSHOT_BEFORE path=%s"), *BeforeShotPath);
		AutoStage = 1;
	}
	else if (AutoStage == 1 && AutoTime >= 2.5f)
	{
		UE_LOG(LogTemp, Display, TEXT("SPF_LAB_AUTO_CUT_COMMAND fixture=%d plane_offset=1.2"), SelectedFixture);
		ExecuteCut(1.2f);
		AutoStage = 2;
	}
	else if (AutoStage == 2 && AutoTime >= 4.0f)
	{
		LogTelemetrySnapshot(TEXT("after_physics_settle_window"));
		FScreenshotRequest::RequestScreenshot(AfterShotPath, false, false);
		UE_LOG(LogTemp, Display, TEXT("SPF_LAB_AUTO_SCREENSHOT_AFTER path=%s"), *AfterShotPath);
		AutoStage = 3;
	}
	else if (AutoStage == 3 && AutoTime >= 6.0f)
	{
		UE_LOG(LogTemp, Display, TEXT("SPF_LAB_AUTO_DONE status=%s"), *CurrentStatus);
		AutoStage = 4;
		FPlatformMisc::RequestExit(false);
	}
}

FString ASangiusMatterLabGameMode::GetLabStatusText() const
{
	return CurrentStatus;
}

void ASangiusMatterLabHUD::DrawHUD()
{
	Super::DrawHUD();
	const ASangiusMatterLabGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<ASangiusMatterLabGameMode>() : nullptr;
	if (!GM)
	{
		return;
	}
	const FSangiusCutOutput& Out = GM->GetLastOutput();
	const FString Line1 = FString::Printf(TEXT("SPF-UE-Lab fixture=%d status=%s"), GM->GetSelectedFixture(), *GM->CurrentStatus);
	const FString Line2 = FString::Printf(TEXT("M=%.6fkg COM=(%.3f,%.3f,%.3f)cm E=%.3fJ time=%.3fms"),
		Out.Conservation.ChildMassSumKg,
		Out.Fragments.Num() ? Out.Fragments[0].CenterOfMassCm.X : 0.0,
		Out.Fragments.Num() ? Out.Fragments[0].CenterOfMassCm.Y : 0.0,
		Out.Fragments.Num() ? Out.Fragments[0].CenterOfMassCm.Z : 0.0,
		Out.Conservation.ChildInternalEnergySumJ, GM->GetLastCutMs());
	const FString Line3 = TEXT("Controls: Space=Cut R=Reset N=Next Up/Down=Plane offset");
	DrawText(Line1, FLinearColor::White, 30.0f, 30.0f, nullptr, 1.4f);
	DrawText(Line2, FLinearColor::Yellow, 30.0f, 60.0f, nullptr, 1.2f);
	DrawText(Line3, FLinearColor::Green, 30.0f, 85.0f, nullptr, 1.0f);
}

ASangiusMatterLabPlayerController::ASangiusMatterLabPlayerController()
{
	bShowMouseCursor = false;
}

void ASangiusMatterLabPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (InputComponent)
	{
		InputComponent->BindKey(EKeys::SpaceBar, IE_Pressed, this, &ASangiusMatterLabPlayerController::SPFCut);
		InputComponent->BindKey(EKeys::R, IE_Pressed, this, &ASangiusMatterLabPlayerController::SPFReset);
		InputComponent->BindKey(EKeys::N, IE_Pressed, this, &ASangiusMatterLabPlayerController::SPFNext);
		InputComponent->BindKey(EKeys::Up, IE_Pressed, this, &ASangiusMatterLabPlayerController::SPFPlaneUp);
		InputComponent->BindKey(EKeys::Down, IE_Pressed, this, &ASangiusMatterLabPlayerController::SPFPlaneDown);
	}
}

void ASangiusMatterLabPlayerController::SPFCut()
{
	if (ASangiusMatterLabGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<ASangiusMatterLabGameMode>() : nullptr)
	{
		GM->ExecuteCut(PlaneOffset);
	}
}

void ASangiusMatterLabPlayerController::SPFReset()
{
	if (ASangiusMatterLabGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<ASangiusMatterLabGameMode>() : nullptr)
	{
		GM->ResetLab();
	}
}

void ASangiusMatterLabPlayerController::SPFNext()
{
	if (ASangiusMatterLabGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<ASangiusMatterLabGameMode>() : nullptr)
	{
		GM->SelectNextFixture();
	}
}

void ASangiusMatterLabPlayerController::SPFPlaneUp()
{
	PlaneOffset = FMath::Clamp(PlaneOffset + 0.05f, 0.2f, 2.0f);
}

void ASangiusMatterLabPlayerController::SPFPlaneDown()
{
	PlaneOffset = FMath::Clamp(PlaneOffset - 0.05f, 0.2f, 2.0f);
}
