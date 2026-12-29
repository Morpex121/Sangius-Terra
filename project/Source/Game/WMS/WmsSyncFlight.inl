#include "WMS/WmsDryPlan.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerraSyncFlight,"WMS.Sync.Flight",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerraSyncFlight::RunTest(const FString&)
{
    using namespace Wms01C;
    const auto Base=FPlatformMisc::GetEnvironmentVariable(TEXT("TL_SYNC_ROOT"));
    const auto Phase=FPlatformMisc::GetEnvironmentVariable(TEXT("TL_SYNC_PHASE"));
    const bool Cold=Phase==TEXT("restore");
    if (Base.IsEmpty() || (!Cold && Phase!=TEXT("write"))) {AddError(TEXT("need flight sandbox and phase"));return false;}
    for (const auto& Plan:WmsDry::Plans)
    {
        const FString Id=UTF8_TO_TCHAR(Plan.World);
        const FName Zone(TEXT("TT5_v1"));
        for(int32 Pass=Cold?2:0;Pass<(Cold?3:2);++Pass)
        {
            const bool Reference=Pass==0;
            const auto Dir=Base/(Reference ? TEXT("control") : TEXT("writer"));
            FScopedWmsConfig Configuration(Dir,Id);
            WmsSyncFixture::FMovingFixture Fixture(FName(*FString::Printf(TEXT("SyncFlight_%s_%d"),*Id,Pass)));
            auto* W=Fixture.Get();
            UWmsCopperRuntimeSubsystem* S=nullptr;
            auto* Mode=BootWms(Fixture,Zone,S,*this);
            if(!Mode || !WaitUntil(W,Mode,S,[&](){return S->GetTestOutstanding()==0;})) return false;
            if(!TestTrue(TEXT("flight authority"),S->IsSessionHeld() && S->HadDiskSnapshotOnActivation()==Cold &&
                S->GetRevision()==(Cold?1:0) && CountAllCopperActors(W)==1)) return false;
            auto* A=FindBody(W,TEXT("TT5_Copper"));
            if(!TestNotNull(TEXT("flight identity"),A)) return false;
            auto* P=Cast<UPrimitiveComponent>(A->GetRootComponent());
            auto* Rune=A->FindComponentByClass<URunePhysicsComponent>();
            auto* M=A->FindComponentByClass<UMaterialStateComponent>();
            if(!TestTrue(TEXT("flight components"),P && P->IsSimulatingPhysics() && P->IsGravityEnabled() && Rune && M)) return false;
            auto Step=[W](){++GFrameCounter; W->Tick(LEVELTICK_All,1.f/60.f);};
            auto Observe=[&](int32 N)
            {
                auto V=[](FVector X){return FString::Printf(TEXT("%.17g,%.17g,%.17g"),X.X,X.Y,X.Z);};
                const auto Q=A->GetActorQuat();
                UE_LOG(LogTemp,Display,TEXT("SYNCFLIGHT recipe=%s pass=%d step=%d revision=%lld actor=%s q=%.17g,%.17g,%.17g,%.17g scale=%s v=%s omega=%s inertia=%s mass=%.17g energy=%.17g temp=%.17g ledger=%.17g"),
                    *Id,Pass,N,(long long)S->GetRevision(),*V(A->GetActorLocation()),Q.X,Q.Y,Q.Z,Q.W,*V(A->GetActorScale3D()),
                    *V(P->GetPhysicsLinearVelocity()),*V(P->GetPhysicsAngularVelocityInRadians()),*V(P->GetInertiaTensor()),
                    double(M->GetMassKg()),double(M->Profile.InternalEnergy_J),double(M->Profile.Temperature_K),
                    double(Rune->GetMagicInjectionJBySource().FindRef(TEXT("Cast"))));
            };
            if(!Cold)
            {
                A->SetActorLocation(FVector(22000.,0.,5000.),false,nullptr,ETeleportType::TeleportPhysics);
                M->ApplyHeatEnergy(0.f);
                const auto CastResult=Rune->ApplyCast({FRune{ERuneId::Fehu,1.f,FVector::ZeroVector}},FRuneCastContext{});
                if(!TestTrue(TEXT("flight Fehu"),CastResult.bStateChangeApplied && !CastResult.bRejected)) return false;
                P->AddImpulse(FVector(37.,0.,0.),NAME_None,true);
                P->AddAngularImpulseInRadians(FVector(0.,0.,0.4),NAME_None,true);
                Step(); Step(); Step();
            }
            if(!TestTrue(TEXT("moving at observation"),P->GetPhysicsLinearVelocity().X>0 &&
                P->GetPhysicsLinearVelocity().Z<0 && P->GetPhysicsAngularVelocityInRadians().Z>0 &&
                Rune->GetMagicInjectionJBySource().FindRef(TEXT("Cast"))>0.f && A->GetActorLocation().X>22000.1)) return false;
            Observe(0);
            if(!Reference && !Cold)
            {
                if(!TestTrue(TEXT("close writer"),S->RequestManagedClose(W)) ||
                    !TestTrue(TEXT("writer ready"),WaitUntil(W,nullptr,S,[&](){return S->IsReadyToClose();}))) return false;
                TestTrue(TEXT("one durable writer generation"),S->GetRevision()==1 && CountAllCopperActors(W)==0 && !S->IsSessionHeld());
                continue;
            }
            Step();
            if(!TestTrue(TEXT("one source after step"),CountAllCopperActors(W)==1 && FindBody(W,TEXT("TT5_Copper"))==A)) return false;
            Observe(1);
            if(Cold)
            {
                S->SetTestPauseHandoffBeforeDetach(true);
                if(!TestTrue(TEXT("late angular close"),S->RequestManagedClose(W)) ||
                   !TestTrue(TEXT("pause before detach"),WaitUntil(W,nullptr,S,[&](){return S->IsHandoffPausedWithLease();}))) return false;
                P->AddAngularImpulseInRadians(FVector(0.,0.2,0.),NAME_None,true);
                S->SetTestPauseHandoffBeforeDetach(false);
                if(!TestTrue(TEXT("angular denial drained"),WaitUntil(W,nullptr,S,[&](){return !S->IsClosePending() && S->GetTestOutstanding()==0;}))) return false;
                TestEqual(TEXT("angular input typed refusal"),S->GetLastError(),FString(TEXT("EVICTION_REFUSED_LIVE_CAPTURE:CHAOS_INPUT_PENDING")));
                TestTrue(TEXT("retained ownership"),S->IsSessionHeld() && S->IsAuthorityActive() && !S->IsReadyToClose() &&
                    FindBody(W,TEXT("TT5_Copper"))==A && CountAllCopperActors(W)==1);
            }
        }
    }
    return true;
}
