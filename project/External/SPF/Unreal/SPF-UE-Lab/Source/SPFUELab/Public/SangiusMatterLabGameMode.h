// SPF-UE-RUNTIME-VALIDATION-1 isolated test lab game mode/controller/HUD.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "SangiusMatterRuntimeAdapter.h"
#include "SangiusMatterLabGameMode.generated.h"

class UProceduralMeshComponent;
class AActor;

UCLASS()
class SPFUELAB_API ASangiusMatterLabHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD() override;
};

UCLASS()
class SPFUELAB_API ASangiusMatterLabGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	ASangiusMatterLabGameMode();
	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	UFUNCTION(BlueprintCallable, Category = "SangiusLab")
	void SelectNextFixture();

	UFUNCTION(BlueprintCallable, Category = "SangiusLab")
	void ExecuteCut(float PlaneOffset);

	UFUNCTION(BlueprintCallable, Category = "SangiusLab")
	void ResetLab();

	UFUNCTION(BlueprintCallable, Category = "SangiusLab")
	FString GetLabStatusText() const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<AActor>> FragmentActors;

	UPROPERTY(Transient)
	TObjectPtr<AActor> ParentActor;

	UPROPERTY(Transient)
	FString CurrentStatus = TEXT("READY_PREPARED_NOT_RUN");

	int32 GetSelectedFixture() const { return SelectedFixture; }
	const FSangiusCutOutput& GetLastOutput() const { return LastOutput; }
	double GetLastCutMs() const { return LastCutMs; }

private:
	void BuildStage();
	void BuildFixture(int32 Index);
	void DestroyCurrentActors();
	AActor* SpawnMeshActor();
	UProceduralMeshComponent* CreateProcMesh(AActor* OwnerActor, const TArray<FVector>& Verts, const TArray<int32>& Tris, bool bCreateCollision);
	void LogFragmentReadback(int32 Index, const FSangiusFragmentView& F, UProceduralMeshComponent* PMC, bool bSimulating) const;
	void LogTelemetrySnapshot(const TCHAR* Tag) const;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UProceduralMeshComponent>> FragmentMeshes;

	UPROPERTY(Transient)
	TObjectPtr<UProceduralMeshComponent> ParentMesh;

	spf::Snapshot CurrentSnapshot;
	spf::Mesh CurrentMesh;
	int32 SelectedFixture = 0;
	int32 CutCount = 0;
	bool bParentVisible = true;
	double LastCutMs = 0.0;
	FSangiusCutOutput LastOutput;
	FString LastError;
	bool bAutoDemo = false;
	float AutoTime = 0.0f;
	int32 AutoStage = 0;
	FString BeforeShotPath;
	FString AfterShotPath;
	bool bBenchMode = false;
	bool bStabilityMode = false;
	int32 BenchFrameCount = 0;
	int32 BenchStartFrame = 0;
	int32 BenchFrameTarget = 120;
	float StabilitySeconds = 120.0f;
	float StabilityElapsed = 0.0f;
	int32 StabilityCycles = 0;
	bool bInjectCollisionFail = false;
	double StabilityStartMemBytes = 0.0;
	void RunAdapterBenchmark();
	bool ValidatePublishState() const;
};

UCLASS()
class SPFUELAB_API ASangiusMatterLabPlayerController : public APlayerController
{
	GENERATED_BODY()
public:
	ASangiusMatterLabPlayerController();
	virtual void SetupInputComponent() override;

	UFUNCTION(Exec)
	void SPFCut();

	UFUNCTION(Exec)
	void SPFReset();

	UFUNCTION(Exec)
	void SPFNext();

	UFUNCTION(Exec)
	void SPFPlaneUp();

	UFUNCTION(Exec)
	void SPFPlaneDown();

	float PlaneOffset = 1.2f; // point Z; plane constant = dot((0.3,0.4,0.5),(0,0,offset)) = 0.6 at center
};
