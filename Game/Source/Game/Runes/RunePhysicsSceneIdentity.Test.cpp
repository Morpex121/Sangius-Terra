#include "RunePhysicsSceneIdentity.h"
#include "Misc/AutomationTest.h"
#include "RunePhysicsSceneSubsystem.h"
#include "Engine/World.h"
#include "RuneCaptureBoundsEligibility.h"

#if WITH_DEV_AUTOMATION_TESTS
namespace
{
using namespace RunePhysicsSceneIdentity;

struct FTestAuthority final : ISourceAuthorityProvider
{
    FBodyDescriptor Expected;
    bool bAccepted = true;
    mutable TFunction<void()> OnRead;

    virtual bool Revalidate(const FSourceAuthority& Authority, FString& Error) const override
    {
        if (OnRead)
        {
            OnRead();
        }
        if (!bAccepted || !(Authority.Descriptor == Expected) || !Authority.Handle.IsValid())
        {
            Error = TEXT("TestSourceMismatch");
            return false;
        }
        return true;
    }
};

FBodyDescriptor Descriptor()
{
    FBodyDescriptor Result;
    Result.PersistentId = FGuid::NewGuid();
    Result.Body = 7;
    Result.SourceId = 11;
    Result.SourceRevision = 0;
    Result.ShapeRevision = 1;
    Result.MaterialRevision = 1;
    Result.Certificate = 13;
    return Result;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSceneIsolation, "Game.Runes.Physics.SceneIdentity.IsolationAndRevocation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneSceneIsolation::RunTest(const FString&)
{
    const TSharedRef<FTestAuthority> Provider = MakeShared<FTestAuthority>();
    Provider->Expected = Descriptor();
    FSceneRegistry A(Provider, 2), B(Provider, 2);
    FSourceAuthority First, Other, Replacement, Read;
    FString Error;
    TestTrue(TEXT("first scene enrollment"), A.Enroll(Provider->Expected, First, Error));
    TestTrue(TEXT("same descriptor in another scene"), B.Enroll(Provider->Expected, Other, Error));
    TestFalse(TEXT("scene identity differs"), First.Handle.Scene == Other.Handle.Scene);
    TestFalse(TEXT("cross scene lookup rejected"), A.IsCurrent(Other.Handle));
    TestFalse(TEXT("duplicate active enrollment rejected"), A.Enroll(Provider->Expected, Read, Error));
    TestTrue(TEXT("revocation"), A.Revoke(First.Handle, Error));
    TestEqual(TEXT("revocation updates active count"), A.ActiveBodyCount(), 0);
    TestFalse(TEXT("stale handle rejected"), A.Resolve(First.Handle, Read, Error));
    TestTrue(TEXT("reenrollment"), A.Enroll(Provider->Expected, Replacement, Error));
    TestTrue(TEXT("generation increases"), Replacement.Handle.Generation > First.Handle.Generation);
    TestFalse(TEXT("stale revoke cannot revoke replacement"), A.Revoke(First.Handle, Error));
    TestTrue(TEXT("other scene remains valid"), B.Resolve(Other.Handle, Read, Error));
    TestTrue(TEXT("replacement remains valid"), A.Resolve(Replacement.Handle, Read, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSceneAuthority, "Game.Runes.Physics.SceneIdentity.SourceAuthorityAndRollback",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneSceneAuthority::RunTest(const FString&)
{
    const TSharedRef<FTestAuthority> Provider = MakeShared<FTestAuthority>();
    Provider->Expected = Descriptor();
    FSceneRegistry Scene(Provider, 1);
    FString Error;
    FSourceAuthority Enrolled;
    TestTrue(TEXT("enroll"), Scene.Enroll(Provider->Expected, Enrolled, Error));
    FSourceAuthority Out = Enrolled;
    ++Provider->Expected.SourceRevision;
    TestFalse(TEXT("source mutation rejected"), Scene.Resolve(Enrolled.Handle, Out, Error));
    TestTrue(TEXT("failure preserves output"), Out.Handle == Enrolled.Handle && Out.Descriptor == Enrolled.Descriptor);
    --Provider->Expected.SourceRevision;
    ++Provider->Expected.MaterialRevision;
    TestFalse(TEXT("material mutation rejected"), Scene.Resolve(Enrolled.Handle, Out, Error));
    --Provider->Expected.MaterialRevision;
    Provider->bAccepted = false;
    TestFalse(TEXT("certificate revoked"), Scene.Resolve(Enrolled.Handle, Out, Error));
    TestTrue(TEXT("revocation works even if source authority has gone"), Scene.Revoke(Enrolled.Handle, Error));
    TestFalse(TEXT("revoked source cannot enroll"), Scene.Enroll(Provider->Expected, Out, Error));
    TestEqual(TEXT("failed admission leaves count"), Scene.ActiveBodyCount(), 0);
    Provider->bAccepted = true;
    TestTrue(TEXT("admit restored source"), Scene.Enroll(Provider->Expected, Out, Error));
    FBodyDescriptor Extra = Provider->Expected;
    Extra.Body = 8;
    Extra.PersistentId = FGuid::NewGuid();
    TestFalse(TEXT("capacity is explicit"), Scene.Enroll(Extra, Out, Error));
    TestEqual(TEXT("capacity retains body"), Scene.ActiveBodyCount(), 1);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSceneReentry, "Game.Runes.Physics.SceneIdentity.ReentryAndInvalidInput",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneSceneReentry::RunTest(const FString&)
{
    const TSharedRef<FTestAuthority> Provider = MakeShared<FTestAuthority>();
    Provider->Expected = Descriptor();
    FSceneRegistry Scene(Provider, 2);
    FSourceAuthority Authority, Output;
    FString Error;
    FBodyDescriptor Invalid = Provider->Expected;
    Invalid.Certificate = 0;
    TestFalse(TEXT("invalid descriptor"), Scene.Enroll(Invalid, Output, Error));
    TestTrue(TEXT("admit"), Scene.Enroll(Provider->Expected, Authority, Error));
    bool bReentrantRevoke = true;
    Provider->OnRead = [&]()
    {
        FString NestedError;
        bReentrantRevoke = Scene.Revoke(Authority.Handle, NestedError);
    };
    TestTrue(TEXT("validated read"), Scene.Resolve(Authority.Handle, Output, Error));
    TestFalse(TEXT("provider callback cannot revoke in-flight read"), bReentrantRevoke);
    TestTrue(TEXT("body retained"), Scene.IsCurrent(Authority.Handle));
    Provider->OnRead = nullptr;
    TestTrue(TEXT("revoke"), Scene.Revoke(Authority.Handle, Error));
    Invalid = Provider->Expected;
    Invalid.Body = 8;
    TestFalse(TEXT("persistent identity cannot alias a different body id"), Scene.Enroll(Invalid, Output, Error));
    return true;
}
namespace
{
struct FWorldTestBinding final : IBodySourceBinding
{
    FBodyDescriptor Value = Descriptor();
    mutable TFunction<void()> Callback;
    virtual bool Describe(FBodyDescriptor& Out, FString&) const override
    {
        Out = Value;
        return true;
    }
    virtual bool Revalidate(const FBodyDescriptor& Candidate, FString&) const override
    {
        if (Callback) { Callback(); }
        return Candidate == Value;
    }
};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSceneWorldIsolation, "Game.Runes.Physics.SceneIdentity.WorldSubsystemIsolation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneSceneWorldIsolation::RunTest(const FString&)
{
    UWorld* A = UWorld::CreateWorld(EWorldType::Game, false);
    UWorld* B = UWorld::CreateWorld(EWorldType::Game, false);
    URunePhysicsSceneSubsystem* SA = A ? A->GetSubsystem<URunePhysicsSceneSubsystem>() : nullptr;
    URunePhysicsSceneSubsystem* SB = B ? B->GetSubsystem<URunePhysicsSceneSubsystem>() : nullptr;
    if (!SA || !SB)
    {
        AddError(TEXT("world scene subsystem missing"));
        if (A) { A->DestroyWorld(false); }
        if (B) { B->DestroyWorld(false); }
        return false;
    }
    const TSharedRef<FWorldTestBinding> Binding = MakeShared<FWorldTestBinding>();
    FSourceAuthority First, Other, Read;
    FString Error;
    TestTrue(TEXT("world A admits generic binding"), SA->Enroll(Binding, First, Error));
    TestTrue(TEXT("world B admits same generic binding"), SB->Enroll(Binding, Other, Error));
    TestFalse(TEXT("world scene ids independent"), SA->SceneId() == SB->SceneId());
    TestFalse(TEXT("cross-world handle rejected"), SB->Resolve(First.Handle, Read, Error));
    bool Nested = true;
    Binding->Callback = [&]() { Nested = SA->Revoke(First.Handle, Error); };
    TestTrue(TEXT("outer source resolves"), SA->Resolve(First.Handle, Read, Error));
    TestFalse(TEXT("world wrapper rejects provider reentry"), Nested);
    Binding->Callback = nullptr;
    TestTrue(TEXT("world A revoke"), SA->Revoke(First.Handle, Error));
    TestFalse(TEXT("world A stale rejected"), SA->Resolve(First.Handle, Read, Error));
    TestTrue(TEXT("world B unaffected"), SB->Resolve(Other.Handle, Read, Error));
    A->DestroyWorld(false);
    TestTrue(TEXT("other world survives teardown"), SB->Resolve(Other.Handle, Read, Error));
    B->DestroyWorld(false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSceneCaptureArbitration,
    "Game.Runes.Physics.SceneIdentity.CompleteCaptureFieldArbitration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneSceneCaptureArbitration::RunTest(const FString&)
{
    const TSharedRef<FTestAuthority> Provider = MakeShared<FTestAuthority>();
    Provider->Expected = Descriptor();
    FSceneRegistry Scene(Provider, 8);
    FString Error;
    FSourceAuthority Source;
    TestTrue(TEXT("source enrollment"), Scene.Enroll(Provider->Expected, Source, Error));
    TestTrue(TEXT("field 7 enrollment"), Scene.RegisterCaptureField(7, Error));
    TestTrue(TEXT("field 3 enrollment"), Scene.RegisterCaptureField(3, Error));
    TestTrue(TEXT("field 12 enrollment"), Scene.RegisterCaptureField(12, Error));
    TestFalse(TEXT("zero field id refused"), Scene.RegisterCaptureField(0, Error));
    TestFalse(TEXT("duplicate field id refused"), Scene.RegisterCaptureField(7, Error));

    uint64 Winner = 999;
    TestTrue(TEXT("complete eligible set arbitrates"),
        Scene.ArbitrateCaptureFields(Source.Handle, {12, 7, 3}, Winner, Error));
    TestEqual(TEXT("winner independent of insertion order"), Winner, uint64(3));
    TestTrue(TEXT("empty complete set explicitly revokes eligibility"),
        Scene.ArbitrateCaptureFields(Source.Handle, {}, Winner, Error));
    TestEqual(TEXT("empty set has no winner"), Winner, uint64(0));
    TestFalse(TEXT("unregistered field is rejected"),
        Scene.ArbitrateCaptureFields(Source.Handle, {7, 44}, Winner, Error));
    TestFalse(TEXT("duplicate in complete field set is rejected"),
        Scene.ArbitrateCaptureFields(Source.Handle, {7, 7}, Winner, Error));
    TestFalse(TEXT("zero in complete field set is rejected"),
        Scene.ArbitrateCaptureFields(Source.Handle, {7, 0}, Winner, Error));

    const FBodyHandle Stale = Source.Handle;
    TestTrue(TEXT("source revoke"), Scene.Revoke(Source.Handle, Error));
    TestFalse(TEXT("stale incarnation cannot arbitrate"),
        Scene.ArbitrateCaptureFields(Stale, {7}, Winner, Error));
    TestTrue(TEXT("field revoke"), Scene.RevokeCaptureField(3, Error));
    TestFalse(TEXT("revoked field is not eligible"),
        Scene.ArbitrateCaptureFields(Stale, {3}, Winner, Error));
    TestEqual(TEXT("arbitration preserves winner on refusal"), Winner, uint64(0));
    return true;
}

namespace
{
struct FTestCapturePolicy final : ICaptureFieldEligibility
{
    bool bEligible = true;
    bool bValid = true;
    mutable int32 Reads = 0;
    mutable TFunction<void()> Callback;
    virtual bool Evaluate(const FSourceAuthority&, bool& Out, FString& Error) const override
    {
        ++Reads;
        if (Callback) { Callback(); }
        if (!bValid) { Error = TEXT("InjectedFieldFault"); return false; }
        Out = bEligible;
        return true;
    }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSceneCaptureDiscovery,
    "Game.Runes.Physics.SceneIdentity.SceneOwnedCaptureDiscovery",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneSceneCaptureDiscovery::RunTest(const FString&)
{
    auto Provider = MakeShared<FTestAuthority>();
    Provider->Expected = Descriptor();
    FSceneRegistry Scene(Provider, 8), Other(Provider, 8);
    FSourceAuthority Source;
    FString Error;
    TestTrue(TEXT("enroll"), Scene.Enroll(Provider->Expected, Source, Error));
    auto Low = MakeShared<FTestCapturePolicy>();
    auto High = MakeShared<FTestCapturePolicy>();
    TestTrue(TEXT("register high first"), Scene.RegisterCaptureField(9, High, Error));
    TestTrue(TEXT("register low second"), Scene.RegisterCaptureField(2, Low, Error));
    uint64 Winner = 999;
    TestTrue(TEXT("scene discovers all policies"), Scene.DiscoverCaptureWinner(Source.Handle, Winner, Error));
    TestEqual(TEXT("minimum eligible wins"), Winner, uint64(2));
    TestEqual(TEXT("nonwinning policy evaluated too"), High->Reads, 1);
    Low->bEligible = false;
    TestTrue(TEXT("ineligible low omitted"), Scene.DiscoverCaptureWinner(Source.Handle, Winner, Error));
    TestEqual(TEXT("high wins"), Winner, uint64(9));
    High->bValid = false;
    TestFalse(TEXT("policy fault fails closed"), Scene.DiscoverCaptureWinner(Source.Handle, Winner, Error));
    TestEqual(TEXT("fault preserves output"), Winner, uint64(9));
    High->bValid = true;
    bool Nested = true;
    Low->Callback = [&]() { FString E; Nested = Scene.RevokeCaptureField(9, E); };
    TestTrue(TEXT("discovery guards mutation"), Scene.DiscoverCaptureWinner(Source.Handle, Winner, Error));
    TestFalse(TEXT("policy cannot remove competing field"), Nested);
    Low->Callback = [&]() { ++Provider->Expected.SourceRevision; };
    TestFalse(TEXT("source mutation during discovery refused"), Scene.DiscoverCaptureWinner(Source.Handle, Winner, Error));
    --Provider->Expected.SourceRevision;
    Low->Callback = nullptr;
    TestFalse(TEXT("cross scene handle refused"), Other.DiscoverCaptureWinner(Source.Handle, Winner, Error));
    TestTrue(TEXT("legacy unqualified field registered"), Scene.RegisterCaptureField(4, Error));
    TestFalse(TEXT("missing policy cannot silently narrow eligible set"), Scene.DiscoverCaptureWinner(Source.Handle, Winner, Error));
    TestTrue(TEXT("remove legacy field"), Scene.RevokeCaptureField(4, Error));
    TestTrue(TEXT("cancel high"), Scene.RevokeCaptureField(9, Error));
    TestTrue(TEXT("no eligible fields"), Scene.DiscoverCaptureWinner(Source.Handle, Winner, Error));
    TestEqual(TEXT("no winner"), Winner, uint64(0));
    TestTrue(TEXT("revoke source"), Scene.Revoke(Source.Handle, Error));
    TestFalse(TEXT("stale source refused"), Scene.DiscoverCaptureWinner(Source.Handle, Winner, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneSceneCapturePermit,
    "Game.Runes.Physics.SceneIdentity.CapturePermitIncarnation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneSceneCapturePermit::RunTest(const FString&)
{
    auto Provider = MakeShared<FTestAuthority>();
    Provider->Expected = Descriptor();
    FSceneRegistry Scene(Provider, 8), Other(Provider, 8);
    FSourceAuthority Source;
    FString Error;
    TestTrue(TEXT("enroll"), Scene.Enroll(Provider->Expected, Source, Error));
    auto Policy = MakeShared<FTestCapturePolicy>();
    TestTrue(TEXT("register"), Scene.RegisterCaptureField(9, Policy, Error));
    FCapturePermit Permit;
    TestTrue(TEXT("prepare"), Scene.PrepareCapture(Source.Handle, Permit, Error));
    TestTrue(TEXT("validate"), Scene.ValidateCapture(Permit, Error));
    TestFalse(TEXT("foreign scene"), Other.ValidateCapture(Permit, Error));
    auto Forged = Permit; ++Forged.Source.Descriptor.Certificate;
    TestFalse(TEXT("descriptor forgery"), Scene.ValidateCapture(Forged, Error));
    TestTrue(TEXT("cancel"), Scene.RevokeCaptureField(9, Error));
    TestFalse(TEXT("cancel invalidates permit"), Scene.ValidateCapture(Permit, Error));
    TestTrue(TEXT("reuse id"), Scene.RegisterCaptureField(9, Policy, Error));
    TestFalse(TEXT("ABA rejected"), Scene.ValidateCapture(Permit, Error));
    TestTrue(TEXT("fresh permit"), Scene.PrepareCapture(Source.Handle, Permit, Error));
    TestTrue(TEXT("competing lower field"), Scene.RegisterCaptureField(2, Policy, Error));
    TestFalse(TEXT("race changes winner"), Scene.ValidateCapture(Permit, Error));
    Policy->bEligible = false;
    const auto Saved = Permit;
    TestFalse(TEXT("empty admission"), Scene.PrepareCapture(Source.Handle, Permit, Error));
    TestEqual(TEXT("failed prepare preserves output"), Permit.Incarnation, Saved.Incarnation);
    Policy->bEligible = true;
    TestTrue(TEXT("prepare new winner"), Scene.PrepareCapture(Source.Handle, Permit, Error));
    ++Provider->Expected.SourceRevision;
    TestFalse(TEXT("external mutation"), Scene.ValidateCapture(Permit, Error));
    --Provider->Expected.SourceRevision;
    TestTrue(TEXT("revoke body"), Scene.Revoke(Source.Handle, Error));
    TestTrue(TEXT("reenroll body"), Scene.Enroll(Provider->Expected, Source, Error));
    TestFalse(TEXT("body ABA rejected"), Scene.ValidateCapture(Permit, Error));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneWorldCapturePermit,
    "Game.Runes.Physics.SceneIdentity.WorldCapturePermitLifecycle",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneWorldCapturePermit::RunTest(const FString&)
{
    UWorld* A = UWorld::CreateWorld(EWorldType::Game, false);
    UWorld* B = UWorld::CreateWorld(EWorldType::Game, false);
    auto* SA = A ? A->GetSubsystem<URunePhysicsSceneSubsystem>() : nullptr;
    auto* SB = B ? B->GetSubsystem<URunePhysicsSceneSubsystem>() : nullptr;
    if (!SA || !SB)
    {
        AddError(TEXT("world subsystem missing"));
        if (A) { A->DestroyWorld(false); }
        if (B) { B->DestroyWorld(false); }
        return false;
    }
    auto Binding = MakeShared<FWorldTestBinding>();
    auto Policy = MakeShared<FTestCapturePolicy>();
    FSourceAuthority Source, Other;
    FCapturePermit Permit, Output;
    FString Error;
    TestTrue(TEXT("enroll A"), SA->Enroll(Binding, Source, Error));
    TestTrue(TEXT("enroll B"), SB->Enroll(Binding, Other, Error));
    TestTrue(TEXT("register A"), SA->RegisterCaptureField(7, Policy, Error));
    TestTrue(TEXT("register B"), SB->RegisterCaptureField(7, Policy, Error));
    TestTrue(TEXT("prepare A"), SA->PrepareCapture(Source.Handle, Permit, Error));
    TestTrue(TEXT("validate A"), SA->ValidateCapture(Permit, Error));
    TestFalse(TEXT("permit cannot cross worlds"), SB->ValidateCapture(Permit, Error));
    bool NestedPrepare = true, NestedValidate = true, NestedCancel = true;
    Policy->Callback = [&]()
    {
        FString NestedError;
        NestedPrepare = SA->PrepareCapture(Source.Handle, Output, NestedError);
        NestedValidate = SA->ValidateCapture(Permit, NestedError);
        NestedCancel = SA->RevokeCaptureField(7, NestedError);
    };
    TestTrue(TEXT("outer validation succeeds"), SA->ValidateCapture(Permit, Error));
    TestFalse(TEXT("nested prepare rejected"), NestedPrepare);
    TestFalse(TEXT("nested validation rejected"), NestedValidate);
    TestFalse(TEXT("nested cancellation rejected"), NestedCancel);
    Policy->Callback = nullptr;
    ++Binding->Value.SourceRevision;
    TestFalse(TEXT("changed source rejected"), SA->ValidateCapture(Permit, Error));
    --Binding->Value.SourceRevision;
    TestTrue(TEXT("cancel"), SA->RevokeCaptureField(7, Error));
    TestTrue(TEXT("register replacement"), SA->RegisterCaptureField(7, Policy, Error));
    TestFalse(TEXT("old field incarnation rejected"), SA->ValidateCapture(Permit, Error));
    TestTrue(TEXT("prepare replacement"), SA->PrepareCapture(Source.Handle, Permit, Error));
    Output = Permit;
    TestFalse(TEXT("foreign prepare fails"), SA->PrepareCapture(Other.Handle, Output, Error));
    TestTrue(TEXT("failed prepare preserves output"), Output.Source.Handle == Permit.Source.Handle &&
        Output.FieldId == Permit.FieldId && Output.Incarnation == Permit.Incarnation);
    TestTrue(TEXT("revoke body"), SA->Revoke(Source.Handle, Error));
    TestFalse(TEXT("revoked source invalidates permit"), SA->ValidateCapture(Permit, Error));
    A->DestroyWorld(false);
    TestFalse(TEXT("unloaded subsystem refuses validation"), SA->ValidateCapture(Permit, Error));
    TestEqual(TEXT("unload diagnostic"), Error, FString(TEXT("SceneUnavailableOrReentry")));
    TestFalse(TEXT("unloaded subsystem refuses preparation"), SA->PrepareCapture(Source.Handle, Output, Error));
    TestTrue(TEXT("surviving world prepares"), SB->PrepareCapture(Other.Handle, Output, Error));
    TestTrue(TEXT("surviving world validates"), SB->ValidateCapture(Output, Error));
    B->DestroyWorld(false);
    return true;
}

namespace {
struct FBoundsBindingTest final : IWholeBodyBoundsBinding
{
    FBodyDescriptor Value = Descriptor();
    RuneAggregateSI::FVector Minimum{-1,-2,-2}, Maximum{1,2,2};
    bool bReadable = true;
    virtual bool Describe(FBodyDescriptor& Out, FString&) const override { Out=Value; return true; }
    virtual bool Revalidate(const FBodyDescriptor& In, FString&) const override { return In==Value; }
    virtual bool ReadPhysicalBounds(RuneAggregateSI::FVector& Lo, RuneAggregateSI::FVector& Hi,
        FString& Error) const override
    {
        if (!bReadable) { Error=TEXT("UnsupportedPhysicalBody"); return false; }
        Lo=Minimum; Hi=Maximum; return true;
    }
};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneBoundsAdmission,
    "Game.Runes.Physics.SceneIdentity.WholeBodyBoundsAdmission",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRuneBoundsAdmission::RunTest(const FString&)
{
    auto Binding=MakeShared<FBoundsBindingTest>();
    auto Provider=MakeShared<FTestAuthority>();
    Provider->Expected=Binding->Value;
    FSceneRegistry Scene(Provider,4);
    FSourceAuthority Source;
    FString Error;
    TestTrue(TEXT("enroll"),Scene.Enroll(Binding->Value,Source,Error));
    auto Policy=MakeShared<FWholeBodySphereEligibility>(Binding,RuneAggregateSI::FVector{0,0,0},3.);
    TestTrue(TEXT("register bounds policy"),Scene.RegisterCaptureField(1,Policy,Error));
    FCapturePermit Permit;
    TestTrue(TEXT("whole box admitted"),Scene.PrepareCapture(Source.Handle,Permit,Error));
    Binding->Maximum.X=4;
    TestFalse(TEXT("moving outside invalidates permit"),Scene.ValidateCapture(Permit,Error));
    Binding->Minimum={-4,-.1,-.1}; Binding->Maximum={4,.1,.1};
    TestFalse(TEXT("intersecting wall is not whole-body capture"),Scene.ValidateCapture(Permit,Error));
    Binding->Minimum={-1,-2,-2}; Binding->Maximum={1,2,2};
    TestTrue(TEXT("current bounds re-evaluated"),Scene.ValidateCapture(Permit,Error));
    Binding->bReadable=false;
    TestFalse(TEXT("unsupported body fails closed"),Scene.ValidateCapture(Permit,Error));
    TestEqual(TEXT("physical refusal preserved"),Error,FString(TEXT("UnsupportedPhysicalBody")));
    Binding->bReadable=true;
    bool Eligible=true;
    FSourceAuthority Foreign=Source; ++Foreign.Descriptor.Body;
    TestTrue(TEXT("other source evaluation succeeds"),Policy->Evaluate(Foreign,Eligible,Error));
    TestFalse(TEXT("other source never admitted"),Eligible);
    return true;
}
#endif
