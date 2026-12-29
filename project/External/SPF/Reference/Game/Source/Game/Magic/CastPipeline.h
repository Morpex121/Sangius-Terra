#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Runes/RuneTypes.h"
#include "Runes/FieldState.h"
#include "Runes/ResonanceComponent.h"
#include "CastPipeline.generated.h"

class URuneCasterComponent;
class URuneLoadoutComponent;
class UResonanceComponent;
class UEnvironmentModifier;
class UMaterialStateComponent;
struct FMaterialProfile;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnMagicCastOverload, const FResonanceOverloadRecord&, Record);

UCLASS(ClassGroup=(Magic), meta=(BlueprintSpawnableComponent))
class GAME_API UCastPipeline : public UActorComponent
{
    GENERATED_BODY()

public:
    UCastPipeline();

    UFUNCTION(BlueprintCallable, Category="Magic|Cast")
    void BindSlotInputs();
    void AddRuneSlotToChain(int32 SlotIndex);

    UFUNCTION(BlueprintCallable, Category="Magic|Cast")
    bool CastPendingChain();

    bool CastChainOnTarget(AActor* Target, const TArray<FRune>& Chain, const FVector& Location, const FVector& Direction);

    UFUNCTION(BlueprintCallable, Category="Magic|Cast")
    void ClearPendingChain();

    UPROPERTY(BlueprintAssignable, Category="Magic|Cast")
    FOnMagicCastOverload OnOverload;

    UFUNCTION(BlueprintPure, Category="Magic|Cast")
    FFieldState GetLastCastFieldState() const { return LastCastFieldState; }

    static TArray<FRune> ApplyEnvironmentToChain(const TArray<FRune>& Chain, float Modifier);
    TArray<FRune> BuildEnvironmentAdjustedChain(const FFieldState& Field, const FMaterialProfile& Material, const FVector& Location) const;

protected:
    virtual void BeginPlay() override;

private:
    UPROPERTY(Transient)
    TObjectPtr<URuneCasterComponent> Caster;

    UPROPERTY(Transient)
    TObjectPtr<URuneLoadoutComponent> Loadout;

    UPROPERTY(Transient)
    TObjectPtr<UResonanceComponent> Resonance;

    UPROPERTY(Transient)
    TObjectPtr<UEnvironmentModifier> EnvironmentModifier;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialStateComponent> MaterialState;

    UPROPERTY(Transient)
    FFieldState LastCastFieldState;

    UFUNCTION()
    void ForwardOverload(const FResonanceOverloadRecord& Record);

    void HandleCastInput();
    TArray<FRune> ProvideEnvironmentAdjustedChain(const FVector& Location) const;
    void AddSlot1();
    void AddSlot2();
    void AddSlot3();
    void AddSlot4();
    void AddSlot5();
};
