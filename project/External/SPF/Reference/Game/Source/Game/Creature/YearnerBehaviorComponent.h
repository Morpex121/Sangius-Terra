#pragma once

#include "CoreMinimal.h"
#include "CreatureBehaviorComponent.h"
#include "YearnerBehaviorComponent.generated.h"

UENUM(BlueprintType)
enum class EYearnerBehaviorState : uint8
{
    Anchored,
    Fading,
    AtPeace
};

/**
 * The Yearner (BESTIARY-CANON.md 3.2, CR4: "aura + anchor").
 * Never attacks physically and never chases. It stays leashed to its
 * animated anchor body; its presence marks nearby living actors with a
 * timed will-loss status. The definition is bUnkillable: damage cannot
 * kill it. When the anchor body is destroyed it fades over
 * FadeDurationSeconds ("fades over a few minutes") and only then finds
 * peace; the anchor's killer suffers a temporary will-loss side effect.
 *
 * The numeric resonance penalty requires a partial channel-drain API on
 * UResonanceComponent that does not exist yet (see CR4 DEPENDENCY flag).
 * Status.WillLoss is the timed mechanical marker; no resonance numbers
 * are invented here.
 */
UCLASS(ClassGroup=(Creature), meta=(BlueprintSpawnableComponent))
class GAME_API UYearnerBehaviorComponent : public UCreatureBehaviorComponent
{
    GENERATED_BODY()
public:
    /** The animated body the soul is bound to. Destroying it is the only path to peace. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Yearner")
    TObjectPtr<AActor> AnchorBody;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Yearner")
    float LeashRadiusUU = 500.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Yearner")
    float DriftSpeedUU = 150.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Yearner")
    float AuraRadiusUU = 800.0f;

    /** Duration of the will-loss marker refreshed by the aura each update. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Yearner")
    float WillLossDurationSeconds = 5.0f;

    /** "Fades over a few minutes" (BESTIARY-CANON 3.2). Balance parameter. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Yearner")
    float FadeDurationSeconds = 180.0f;

    /** Temporary will-loss side effect on the anchor body's killer. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Creature|Yearner")
    float AnchorKillerWillLossDurationSeconds = 30.0f;

    UFUNCTION(BlueprintCallable, Category = "Creature|Yearner")
    void SetAnchorBody(AActor* NewAnchor);

    /** Recorded by the combat pipeline (mirrors UCreatureDropComponent::SetKiller). */
    UFUNCTION(BlueprintCallable, Category = "Creature|Yearner")
    void SetAnchorKiller(AActor* Killer);

    UFUNCTION(BlueprintPure, Category = "Creature|Yearner")
    EYearnerBehaviorState GetYearnerState() const { return State; }

    virtual void UpdateBehavior(float DeltaSeconds) override;

protected:
    virtual void BeginPlay() override;

private:
    UFUNCTION()
    void HandleAnchorDeath();

    void BindAnchor();
    void StartFading();

    UPROPERTY(VisibleAnywhere, Category = "Creature|Yearner")
    EYearnerBehaviorState State = EYearnerBehaviorState::Anchored;

    float FadeRemainingSeconds = 0.0f;
    bool bAnchorBound = false;

    UPROPERTY()
    TObjectPtr<AActor> AnchorKiller;
};
