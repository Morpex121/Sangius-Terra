#include "CastPipeline.h"
#include "Runes/RuneCasterComponent.h"
#include "Runes/RuneLoadoutComponent.h"
#include "Runes/ResonanceComponent.h"
#include "Runes/RuneMatrix.h"
#include "Runes/FieldState.h"
#include "Materials/MaterialProfile.h"
#include "Materials/MaterialStateComponent.h"
#include "EnvironmentModifier.h"
#include "Runes/RunePhysicsTypes.h"
#include "Engine/World.h"
#include "Components/InputComponent.h"
#include "GameFramework/Actor.h"
#include "InputCoreTypes.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

UCastPipeline::UCastPipeline()
{
    PrimaryComponentTick.bCanEverTick = false;
}

void UCastPipeline::BeginPlay()
{
    Super::BeginPlay();
    if (!GetOwner()) return;
    Caster = GetOwner()->FindComponentByClass<URuneCasterComponent>();
    Loadout = GetOwner()->FindComponentByClass<URuneLoadoutComponent>();
    Resonance = GetOwner()->FindComponentByClass<UResonanceComponent>();
    MaterialState = GetOwner()->FindComponentByClass<UMaterialStateComponent>();
    EnvironmentModifier = NewObject<UEnvironmentModifier>(this);
    if (Resonance) Resonance->OnOverload.AddDynamic(this, &UCastPipeline::ForwardOverload);
    if (Caster)
    {
        Caster->SetCastChainProvider(FRuneCastChainProvider::CreateUObject(
            this, &UCastPipeline::ProvideEnvironmentAdjustedChain));
    }
    BindSlotInputs();
}

void UCastPipeline::BindSlotInputs()
{
    APawn* Pawn = Cast<APawn>(GetOwner());
    APlayerController* Controller = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    UInputComponent* Input = Controller ? Controller->InputComponent.Get() : nullptr;
    if (!Input) return;

    Input->BindKey(EKeys::One, IE_Pressed, this, &UCastPipeline::AddSlot1);
    Input->BindKey(EKeys::Two, IE_Pressed, this, &UCastPipeline::AddSlot2);
    Input->BindKey(EKeys::Three, IE_Pressed, this, &UCastPipeline::AddSlot3);
    Input->BindKey(EKeys::Four, IE_Pressed, this, &UCastPipeline::AddSlot4);
    Input->BindKey(EKeys::Five, IE_Pressed, this, &UCastPipeline::AddSlot5);
    Input->BindKey(EKeys::Q, IE_Pressed, this, &UCastPipeline::HandleCastInput);
    Input->BindKey(EKeys::MiddleMouseButton, IE_Pressed, this, &UCastPipeline::HandleCastInput);
}

void UCastPipeline::AddRuneSlotToChain(int32 SlotIndex)
{
    if (Loadout && SlotIndex >= 0 && SlotIndex < 5)
    {
        Loadout->AddSlotToChain(SlotIndex);
    }
}

void UCastPipeline::HandleCastInput() { CastPendingChain(); }

void UCastPipeline::AddSlot1() { AddRuneSlotToChain(0); }
void UCastPipeline::AddSlot2() { AddRuneSlotToChain(1); }
void UCastPipeline::AddSlot3() { AddRuneSlotToChain(2); }
void UCastPipeline::AddSlot4() { AddRuneSlotToChain(3); }
void UCastPipeline::AddSlot5() { AddRuneSlotToChain(4); }

TArray<FRune> UCastPipeline::ApplyEnvironmentToChain(const TArray<FRune>& Chain, float Modifier)
{
    TArray<FRune> Modified = Chain;
    if (!FMath::IsFinite(Modifier) || Modifier < 0.f) return Modified;
    for (FRune& Rune : Modified) Rune.Magnitude = FMath::Clamp(Rune.Magnitude * Modifier, 0.1f, 10.f);
    return Modified;
}

TArray<FRune> UCastPipeline::BuildEnvironmentAdjustedChain(const FFieldState& Field, const FMaterialProfile& Material, const FVector& Location) const
{
    if (!Loadout || !EnvironmentModifier)
    {
        return {};
    }
    const float Modifier = EnvironmentModifier->GetEnvironmentModifier(Field, Material, Location);
    return ApplyEnvironmentToChain(Loadout->GetPendingChain(), Modifier);
}

TArray<FRune> UCastPipeline::ProvideEnvironmentAdjustedChain(const FVector& Location) const
{
    const FFieldState Field = LastCastFieldState;
    const FMaterialProfile Material = MaterialState ? MaterialState->Profile : FMaterialProfile();
    return BuildEnvironmentAdjustedChain(Field, Material, Location);
}

void UCastPipeline::ForwardOverload(const FResonanceOverloadRecord& Record)
{
    OnOverload.Broadcast(Record);
}

bool UCastPipeline::CastChainOnTarget(AActor* Target, const TArray<FRune>& Chain, const FVector& Location, const FVector& Direction)
{
    // Evaluate the adjusted chain once so payment and field state use identical magnitudes.
    if (!Target || !Resonance || Chain.IsEmpty()) return false;

    const FMaterialProfile Material = MaterialState ? MaterialState->Profile : FMaterialProfile();
    const FFieldState Initial = LastCastFieldState;
    const float Modifier = EnvironmentModifier
        ? EnvironmentModifier->GetEnvironmentModifier(Initial, Material, Location)
        : 1.0f;
    const TArray<FRune> AdjustedChain = ApplyEnvironmentToChain(Chain, Modifier);

    EResonanceRejection Rejection = EResonanceRejection::EmptyChain;
    if (!Resonance->ValidateChain(AdjustedChain, Rejection))
    {
        Resonance->ReportInvalidChain(Rejection);
        return false;
    }

    FRuneCastContext Context;
    Context.HitPosition = Location;
    Context.CastDirection = Direction.IsNearlyZero() ? FVector::ForwardVector : Direction.GetSafeNormal();
    const FRuneCastOutcome Outcome = URuneMatrix::CastChainAtActorDetailed(Target, AdjustedChain, Context);
    if (!Outcome.AnyEffect() || !Resonance->TrySpend(AdjustedChain)) return false;

    FRuneChain RuneChain;
    RuneChain.Runes = AdjustedChain;
    FEnvironmentState Environment;
    Environment.ApplyMaterialDefaults();
    LastCastFieldState = URuneMatrix::ApplyChain(RuneChain, Initial, Environment);
    if (MaterialState)
    {
        MaterialState->ApplyHeat(LastCastFieldState.Temperature - Initial.Temperature);
    }
    return true;
}

bool UCastPipeline::CastPendingChain()
{
    if (!Caster || !Loadout || Loadout->GetPendingChain().IsEmpty())
    {
        return false;
    }
    return Caster->CastAtCursor();
}

void UCastPipeline::ClearPendingChain()
{
    if (Loadout) Loadout->ClearChain();
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMagicCastPipelineTest, "Game.Magic.CastPipeline", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMagicCastPipelineTest::RunTest(const FString& Parameters)
{
    (void)Parameters;
    TArray<FRune> Chain;
    FRune Rune;
    Rune.Id = ERuneId::Fehu;
    Rune.Magnitude = 1.0f;
    Chain.Add(Rune);

    const TArray<FRune> Adjusted = UCastPipeline::ApplyEnvironmentToChain(Chain, 2.0f);
    TestEqual(TEXT("Environment modifier preserves chain length"), Adjusted.Num(), 1);
    TestEqual(TEXT("Environment modifier scales rune magnitude"), Adjusted[0].Magnitude, 2.0f);
    return true;
}
#endif
