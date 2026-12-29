#pragma once

#include "Misc/AutomationTest.h"
#include "HAL/PlatformTime.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "UObject/StrongObjectPtr.h"
#include "RuneInputRuntimeBindings.h"
#include "RuneLocomotionBindings.h"

#if WITH_DEV_AUTOMATION_TESTS
/** Scoped transient-context fixture; normal possession, sweep and deferred rebuild remain engine-driven. */
class FRuneInputReadyCommand final : public IAutomationLatentCommand
{
public:
    FRuneInputReadyCommand(FAutomationTestBase* InTest, TFunction<bool()> InCheck)
        : Test(InTest), Check(MoveTemp(InCheck)), Started(FPlatformTime::Seconds()) {}
    virtual ~FRuneInputReadyCommand() override { RestoreContexts(); }

    virtual bool Update() override
    {
        if (GEngine)
        {
            for (const FWorldContext& Context : GEngine->GetWorldContexts())
            {
                UWorld* World = Context.World();
                if (!World || !World->IsGameWorld()) { continue; }
                APlayerController* PC = World->GetFirstPlayerController();
                auto* Slots = World->GetSubsystem<URuneInputRuntimeBindingsSubsystem>();
                auto* Move = World->GetSubsystem<URuneLocomotionBindingsSubsystem>();
                ULocalPlayer* LP = PC ? PC->GetLocalPlayer() : nullptr;
                auto* Input = LP ? LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
                if (!PC || !PC->IsLocalController() || !PC->GetPawn() || !PC->PlayerInput
                    || !Input || !Slots || !Move)
                {
                    continue;
                }
                if (!bPrepared)
                {
                    Owner = Input;
                    const TCHAR* Paths[] = {
                        TEXT("/Game/Input/IMC_Default.IMC_Default"),
                        TEXT("/Game/Input/IMC_MouseLook.IMC_MouseLook")
                    };
                    for (const TCHAR* Path : Paths)
                    {
                        UInputMappingContext* Mapping = LoadObject<UInputMappingContext>(nullptr, Path);
                        int32 Priority = 0;
                        if (Mapping && Input->HasMappingContext(Mapping, Priority))
                        {
                            SavedContexts.Emplace(Mapping);
                            SavedPriorities.Add(Priority);
                            Input->RemoveMappingContext(Mapping);
                        }
                    }
                    bPrepared = true;
                    UE_LOG(LogTemp, Display, TEXT("Input fixture: map=%s PC=%s pawn=%s suspended=%d"),
                        *World->GetMapName(), *PC->GetName(), *PC->GetPawn()->GetName(), SavedContexts.Num());
                    return false;
                }
                if (Input != Owner.Get()) { continue; }
                if (!bChecked)
                {
                    if (Slots->GetBoundControllerCount() > 0 && Move->GetBoundControllerCount() > 0)
                    {
                        if (++ReadyFrames >= 2)
                        {
                            Test->TestTrue(TEXT("Input fixture: runtime assertions completed"), Check());
                            RestoreContexts();
                            bChecked = true;
                            ReadyFrames = 0;
                            Started = FPlatformTime::Seconds();
                        }
                        return false;
                    }
                }
                else
                {
                    bool bRestored = true;
                    for (int32 Index = 0; Index < SavedContexts.Num(); ++Index)
                    {
                        int32 Priority = 0;
                        bRestored &= Input->HasMappingContext(SavedContexts[Index].Get(), Priority)
                            && Priority == SavedPriorities[Index];
                    }
                    const bool bYielded = SavedContexts.IsEmpty()
                        || (Slots->GetBoundControllerCount() == 0 && Move->GetBoundControllerCount() == 0);
                    if (bRestored && bYielded)
                    {
                        if (++ReadyFrames >= 2)
                        {
                            Test->TestTrue(TEXT("Input fixture: restored slot mappings applied"),
                                URuneInputRuntimeBindingsSubsystem::AlreadyHasSlotBindings(Input));
                            Test->TestTrue(TEXT("Input fixture: restored locomotion mappings applied"),
                                URuneLocomotionBindingsSubsystem::AlreadyHasLocomotionBindings(Input));
                            UE_LOG(LogTemp, Display, TEXT("Input fixture: restored=%d; production ownership re-entered"),
                                SavedContexts.Num());
                            return true;
                        }
                        return false;
                    }
                }
            }
        }
        ReadyFrames = 0;
        if (FPlatformTime::Seconds() - Started >= 10.0)
        {
            RestoreContexts();
            Test->AddError(FString::Printf(TEXT("Input lifecycle timeout: phase=%s prepared=%d contexts=%d within 10s"),
                bChecked ? TEXT("restore/yield") : TEXT("possession/runtime"), bPrepared, SavedContexts.Num()));
            return true;
        }
        return false;
    }
private:
    void RestoreContexts()
    {
        if (bRestorationRequested) { return; }
        if (UEnhancedInputLocalPlayerSubsystem* Input = Owner.Get())
        {
            for (int32 Index = 0; Index < SavedContexts.Num(); ++Index)
            {
                Input->AddMappingContext(SavedContexts[Index].Get(), SavedPriorities[Index]);
            }
        }
        bRestorationRequested = true;
    }

    FAutomationTestBase* Test;
    TFunction<bool()> Check;
    double Started;
    int32 ReadyFrames = 0;
    bool bPrepared = false;
    bool bChecked = false;
    bool bRestorationRequested = false;
    TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> Owner;
    TArray<TStrongObjectPtr<UInputMappingContext>> SavedContexts;
    TArray<int32> SavedPriorities;
};
#endif
