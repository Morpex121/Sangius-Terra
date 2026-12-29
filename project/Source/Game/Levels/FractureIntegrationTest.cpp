#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Magic/CastPipeline.h"
#include "Magic/EnvironmentModifier.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/MaterialProfile.h"
#include "Runes/RuneMatrix.h"
#include "Runes/RunePhysicsComponent.h"
#include "Runes/RuneVoxelBlock.h"
#include "Runes/ResonanceComponent.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FFractureIntegrationTest,
    "Game.Levels.FractureIntegration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FFractureIntegrationTest::RunTest(const FString& Parameters)
{
    (void)Parameters;

    const UWorld::InitializationValues Initialization = UWorld::InitializationValues()
        .AllowAudioPlayback(false)
        .CreatePhysicsScene(true)
        .CreateNavigation(false)
        .CreateAISystem(false)
        .ShouldSimulatePhysics(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr,
        true, ERHIFeatureLevel::Num, &Initialization);
    if (!TestNotNull(TEXT("Fracture integration world created"), World))
    {
        return false;
    }

    ARuneVoxelBlock* Block = ARuneVoxelBlock::SpawnVoxelBlock(
        World, FVector(1000.0f, 0.0f, 100.0f), EMaterialType::Stone);
    if (!TestNotNull(TEXT("Stone voxel block spawned"), Block))
    {
        World->DestroyWorld(false);
        return false;
    }

    UMaterialStateComponent* BlockMaterial = NewObject<UMaterialStateComponent>(Block);
    Block->AddInstanceComponent(BlockMaterial);
    BlockMaterial->Profile = MakeStoneProfile();
    BlockMaterial->Profile.FractureThreshold = 50.0f;
    BlockMaterial->Profile.Brittleness = 0.8f;
    BlockMaterial->RegisterComponent();
    TestNotNull(TEXT("Block MaterialStateComponent available"), BlockMaterial);

    AActor* Caster = World->SpawnActor<AActor>(FVector::ZeroVector, FRotator::ZeroRotator);
    if (!TestNotNull(TEXT("Magic caster actor spawned"), Caster))
    {
        World->DestroyWorld(false);
        return false;
    }

    UResonanceComponent* Resonance = NewObject<UResonanceComponent>(Caster);
    Caster->AddInstanceComponent(Resonance);
    Resonance->RegisterComponent();

    UMaterialStateComponent* CasterMaterial = NewObject<UMaterialStateComponent>(Caster);
    Caster->AddInstanceComponent(CasterMaterial);
    CasterMaterial->Profile = MakeStoneProfile();
    CasterMaterial->RegisterComponent();

    UCastPipeline* Pipeline = NewObject<UCastPipeline>(Caster);
    Caster->AddInstanceComponent(Pipeline);
    Pipeline->RegisterComponent();

    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();
    if (!Block->HasActorBegunPlay())
    {
        Block->DispatchBeginPlay();
    }
    if (!Caster->HasActorBegunPlay())
    {
        Caster->DispatchBeginPlay();
    }

    TestNotNull(TEXT("Voxel block has production rune physics component"),
        Block->FindComponentByClass<URunePhysicsComponent>());

    TArray<FRune> Chain;
    FRune Fehu;
    Fehu.Id = ERuneId::Fehu;
    Chain.Add(Fehu);
    FRune Isa;
    Isa.Id = ERuneId::Isa;
    Chain.Add(Isa);

    // Derive the shock for the exact environment-adjusted chain used by the
    // public CastPipeline target-cast API, without changing the production cast code.
    FFieldState InitialField;
    UEnvironmentModifier* Environment = NewObject<UEnvironmentModifier>();
    const float Modifier = Environment->GetEnvironmentModifier(
        InitialField, BlockMaterial->Profile, Block->GetActorLocation());
    const TArray<FRune> AdjustedChain = UCastPipeline::ApplyEnvironmentToChain(Chain, Modifier);
    FRuneChain RuneChain;
    RuneChain.Runes = AdjustedChain;
    FEnvironmentState StoneEnvironment;
    StoneEnvironment.Material = EMaterialType::Stone;
    StoneEnvironment.ApplyMaterialDefaults();
    const FFieldState CastResult = URuneMatrix::ApplyChain(
        RuneChain, InitialField, StoneEnvironment);

    TestTrue(TEXT("[Fehu, Isa] thermal shock exceeds stone fracture threshold"),
        BlockMaterial->ShouldFracture(CastResult.ThermalShock));

    const bool bCastApplied = Pipeline->CastChainOnTarget(
        Block, Chain, Block->GetActorLocation(), FVector::ForwardVector);
    TestTrue(TEXT("CastPipeline applied [Fehu, Isa] to the stone block"), bCastApplied);
    TestTrue(TEXT("Production fracture path hid the block"), Block->IsHidden());

    Block->UpdateVoxelReaction();
    TestTrue(TEXT("Block recorded fracture"), Block->WasFractured());
    TestTrue(TEXT("Voxel debris scatter completed"), Block->IsScattered());
    TestTrue(TEXT("Intact solid mesh is hidden"), Block->IsSolidHidden());
    TestEqual(TEXT("Fracture produced the block's voxel debris cells"),
        Block->GetCellCount(), ARuneVoxelBlock::CellCount);

    World->DestroyWorld(false);
    return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
