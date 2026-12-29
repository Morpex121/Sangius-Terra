#include "Misc/AutomationTest.h"
#if WITH_DEV_AUTOMATION_TESTS && PLATFORM_WINDOWS
#include "ARS/ArsStaticVisualBackend.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformMisc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace WgsHarness
{
    bool WgsHarnessSha256Hex(const uint8* Data, int32 NumBytes, FString& OutHex);
}

namespace CentralCopperTest
{
    bool Verify(const FString& Path, const FString& Expected)
    {
        TArray<uint8> Bytes;
        FString Actual;
        return Expected.Len()==64 && FFileHelper::LoadFileToArray(Bytes,*Path)
            && WgsHarness::WgsHarnessSha256Hex(Bytes.GetData(),Bytes.Num(),Actual)
            && Actual.Equals(Expected,ESearchCase::IgnoreCase);
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCentralCopperProjectionTest, "Game.Central.CopperProjection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCentralCopperProjectionTest::RunTest(const FString& Parameters)
{
    using namespace ArsStaticVisual;
    const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Central"));
    const FString Library = Root/TEXT("CentralCatalog.dll");
    const FString Catalog = Root/TEXT("materials.csv");
    const FString Expected = FPlatformMisc::GetEnvironmentVariable(TEXT("TL_CATALOG_DLL_SHA256"));
    if (!TestTrue(TEXT("explicit test-only DLL hash"), CentralCopperTest::Verify(Library,Expected)) ||
        !TestTrue(TEXT("SPF catalog pin"), CentralCopperTest::Verify(Catalog,TEXT("4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69"))) ||
        !TestTrue(TEXT("Game catalog pin"), CentralCopperTest::Verify(FPaths::ProjectDir()/TEXT("docs/data/materials.csv"),TEXT("cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1")))) return false;
    void* Lib = FPlatformProcess::GetDllHandle(*Library);
    if (!TestTrue(TEXT("load verified SPF consumer"), Lib!=nullptr)) return false;
    ON_SCOPE_EXIT { FPlatformProcess::FreeDllHandle(Lib); };
    using FRead = int(*)(const char*,const char*,double*);
    const auto Read = reinterpret_cast<FRead>(FPlatformProcess::GetDllExport(Lib,TEXT("CentralCopperV1")));
    if (!TestTrue(TEXT("export"), Read!=nullptr)) return false;
    double Density = -1;
    TestEqual(TEXT("unknown refused"), Read(TCHAR_TO_UTF8(*Catalog),"Unknown",&Density),2);
    TestEqual(TEXT("water disabled"), Read(TCHAR_TO_UTF8(*Catalog),"Water",&Density),2);
    TestEqual(TEXT("output unchanged"),Density,-1.);
    if (!TestEqual(TEXT("copper"),Read(TCHAR_TO_UTF8(*Catalog),"Copper",&Density),0)) return false;
    TestEqual(TEXT("SI kg/m3"),Density,8960.);
    const UWorld::InitializationValues Init = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&Init);
    if (!TestNotNull(TEXT("isolated world"),World)) return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();
    FString FirstDigest;
    for (int32 Index=0;Index<2;++Index)
    {
        const FString Name = Index==0 ? TEXT("metal_lab") : TEXT("mixed_lab");
        const FString File = FPaths::ProjectDir()/TEXT("docs/TERRALAB-CENTRAL-INTEGRATION-1/ADDITIVE")/(Name+TEXT(".plan.json"));
        const FString Pin = Index==0 ? TEXT("3b065952127ad36d35b9eabaa5db0b9e72f6f3c0edd6a17e53627387a8194f08")
            : TEXT("0140e94884fa862dd29e95f96f0ce067780d49e3074bf063ea65424fb2efb99b");
        FString Raw;
        TSharedPtr<FJsonObject> Plan;
        if (!TestTrue(TEXT("exact WGS plan"), CentralCopperTest::Verify(File,Pin) &&
            FFileHelper::LoadFileToString(Raw,*File) && FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Raw),Plan) && Plan.IsValid())) return false;
        FSnapshot Snap;
        Snap.WorldId=FString::Printf(TEXT("world:%s"),*World->GetName());
        Snap.Sequence=1;
        for (const auto& Value:Plan->GetArrayField(TEXT("features")))
        {
            const auto Feature=Value->AsObject();
            const TSharedPtr<FJsonObject>* Material=nullptr;
            if (!Feature->TryGetObjectField(TEXT("material_ref"), Material) ||
                (*Material)->GetStringField(TEXT("material_id"))!=TEXT("Copper")) continue;
            const auto& XY=Feature->GetArrayField(TEXT("position_mm"));
            if (!TestEqual(TEXT("2D coordinates"),XY.Num(),2) ||
                !TestEqual(TEXT("density agreement"),(*Material)->GetObjectField(TEXT("properties"))->GetNumberField(TEXT("density")),Density)) return false;
            FEntitySpec& Spec=Snap.Entities.AddDefaulted_GetRef();
            Spec.EntityId=Feature->GetStringField(TEXT("id"));
            Spec.Transform=FTransform(FVector(XY[0]->AsNumber()/10.,XY[1]->AsNumber()/10.,0.));
            Spec.MaterialPath=TEXT("/Game/SangiusTerra/Materials/Visuals/MI_ST_Copper.MI_ST_Copper");
            Spec.AllowedModes.Add(EMode::Individual);
        }
        if (!TestEqual(TEXT("copper subset only"),Snap.Entities.Num(),4)) return false;
        TestEqual(TEXT("first X in cm"),Snap.Entities[0].Transform.GetLocation().X,Index==0?738.:1540.7);
        FArsStaticVisualBackend Backend;
        FString Reason;
        TestFalse(TEXT("no automatic activation"),Backend.IsDefaultActivationEnabled());
        if (!TestTrue(TEXT("init ARS"),Backend.Initialize(World, FCaps(),Reason))) return false;
        ON_SCOPE_EXIT { Backend.Shutdown(); };
        if (!TestTrue(TEXT("project"),Backend.ApplySnapshot(Snap,Reason))) return false;
        Backend.Flush(0);
        const FString Digest=Backend.GetAcceptedAuthoritativeDigest();
        TestFalse(TEXT("distinct plans"),Digest.IsEmpty() || Digest==FirstDigest);
        FirstDigest=Digest;
        TestEqual(TEXT("visual count"),Backend.GetActiveVisualCount(),4);
        for (const auto& Spec:Snap.Entities)
        {
            const FEntry* Entry=Backend.FindEntry(Spec.EntityId);
            if (!Entry || !Entry->IndividualComponent.IsValid()) { AddError(TEXT("missing component")); return false; }
            const auto* Mesh=Entry->IndividualComponent.Get();
            TestTrue(TEXT("no physical authority"),Mesh->GetCollisionEnabled()==ECollisionEnabled::NoCollision && !Mesh->IsSimulatingPhysics());
            TestTrue(TEXT("mm to cm"),Mesh->GetComponentTransform().Equals(Spec.Transform,0.001));
        }
        TestFalse(TEXT("stale sequence denied"),Backend.ApplySnapshot(Snap,Reason));
        TestEqual(TEXT("stable after refusal"),Backend.GetAcceptedAuthoritativeDigest(),Digest);
        FSnapshot Removed=Snap;
        Removed.Sequence=2;
        Removed.Tombstones.Add(Removed.Entities[0].EntityId);
        Removed.Entities.RemoveAt(0);
        TestTrue(TEXT("withdraw one"),Backend.ApplySnapshot(Removed,Reason));
        Backend.Flush(0);
        TestEqual(TEXT("three remain"),Backend.GetActiveVisualCount(),3);
        Snap.Sequence=3;
        TestFalse(TEXT("no resurrection"),Backend.ApplySnapshot(Snap,Reason));
        TestEqual(TEXT("still three"),Backend.GetActiveVisualCount(),3);
        AddInfo(Name+TEXT(" copper-only projection ")+Digest);
    }
    return true;
}
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "Playable/PlayableLabDirector.h"
#include "Playable/PlayableLabMapGate.h"
#include "Materials/MaterialStateComponent.h"
#include "UnrealClient.h"
#include "Tests/AutomationCommon.h"
#include "Camera/CameraActor.h"
#include "GameFramework/PlayerController.h"

DEFINE_LATENT_AUTOMATION_COMMAND_ONE_PARAMETER(FCentralStationShot, FString, FileName);
bool FCentralStationShot::Update()
{
    FScreenshotRequest::RequestScreenshot(FileName,true,false);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCentralLiveCopperTest, "Game.Central.LiveCopper",
    EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FCentralLiveCopperTest::RunTest(const FString& Parameters)
{
    UWorld* Lab=nullptr;
    for (const FWorldContext& Context:GEngine->GetWorldContexts())
    {
        if (Context.WorldType==EWorldType::Game && Context.World() &&
            PlayableLabMapGate::IsTerraLabMap(Context.World()->GetMapName())) Lab=Context.World();
    }
    if (!TestNotNull(TEXT("L_TerraLab game world"),Lab)) return false;
    APlayableLabDirector* Guide=nullptr;
    int32 Count=0;
    for (TActorIterator<APlayableLabDirector> It(Lab);It;++It) { Guide=*It; ++Count; }
    if (!TestEqual(TEXT("single director"),Count,1)) return false;
    TestEqual(TEXT("guide"),Guide->GetObjectiveCount(),10);
    AActor* Copper=Guide->GetCopperSample();
    if (!TestNotNull(TEXT("physical station"),Copper)) return false;
    const auto* State=Copper->FindComponentByClass<UMaterialStateComponent>();
    if (!TestNotNull(TEXT("material"),State)) return false;
    const float Temperature=State->Profile.Temperature_K;
    const float Mass=State->GetMassKg();
    TestTrue(TEXT("finite mass and temperature"), FMath::IsFinite(Mass) && Mass>0 &&
        FMath::IsFinite(Temperature) && Temperature>0);
    const FString Root=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Central"));
    const FString Library=Root/TEXT("CentralCatalog.dll");
    const FString Catalog=Root/TEXT("materials.csv");
    const FString Pin=FPlatformMisc::GetEnvironmentVariable(TEXT("TL_CATALOG_DLL_SHA256"));
    if (!TestTrue(TEXT("test package pins"),CentralCopperTest::Verify(Library,Pin) &&
        CentralCopperTest::Verify(Catalog,TEXT("4d1e1bbb3b743a708445640bb374fa2e36d39ca77a4e2971c84b5c19acaf8a69")))) return false;
    void* Lib=FPlatformProcess::GetDllHandle(*Library);
    if (!TestTrue(TEXT("load"),Lib!=nullptr)) return false;
    ON_SCOPE_EXIT { FPlatformProcess::FreeDllHandle(Lib); };
    using FRead=int(*)(const char*,const char*,double*);
    const auto Read=reinterpret_cast<FRead>(FPlatformProcess::GetDllExport(Lib,TEXT("CentralCopperV1")));
    double Density=-1.;
    if (!TestTrue(TEXT("read live sample ID"), Read && Read(TCHAR_TO_UTF8(*Catalog),
        TCHAR_TO_UTF8(*State->Profile.MaterialName.ToString()),&Density)==0)) return false;
    TestEqual(TEXT("density SI"),Density,static_cast<double>(State->Profile.Density_kgm3));
    TestEqual(TEXT("mass invariant"),State->GetMassKg(),Mass);
    TestEqual(TEXT("temperature invariant"),State->Profile.Temperature_K,Temperature);
    AddInfo(FString::Printf(TEXT("Live copper %.6f kg %.6f K %.3f kg/m3"),Mass,Temperature,Density));
    APlayerController* PC=Lab->GetFirstPlayerController();
    if (!TestNotNull(TEXT("controller"),PC)) return false;
    const FVector Target=Copper->GetActorLocation();
    const FVector Eye=Target+FVector(92,-70,66);
    auto* Camera=Lab->SpawnActor<ACameraActor>(Eye,(Target-Eye).Rotation());
    if (!TestNotNull(TEXT("camera"),Camera)) return false;
    PC->SetViewTarget(Camera);
    TestTrue(TEXT("live station centered"),PC->GetViewTarget()==Camera &&
        FVector::DotProduct(Camera->GetActorForwardVector(),(Target-Camera->GetActorLocation()).GetSafeNormal())>0.999);
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(2.0f));
    ADD_LATENT_AUTOMATION_COMMAND(FCentralStationShot(Root/TEXT("LiveCopper.png")));
    ADD_LATENT_AUTOMATION_COMMAND(FWaitLatentCommand(3.0f));
    return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCentralStoredCopperTest, "Game.Central.StoredCopperProjection",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FCentralStoredCopperTest::RunTest(const FString& Parameters)
{
    using namespace ArsStaticVisual;
    const UWorld::InitializationValues Init = UWorld::InitializationValues().AllowAudioPlayback(false)
        .CreatePhysicsScene(true).CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false);
    UWorld* World = UWorld::CreateWorld(EWorldType::Game,false,NAME_None,nullptr,true,ERHIFeatureLevel::Num,&Init);
    if (!TestNotNull(TEXT("isolated world"),World)) return false;
    ON_SCOPE_EXIT { World->DestroyWorld(false); };
    World->InitializeActorsForPlay(FURL());
    World->BeginPlay();
    FString Reason;
    FArsStaticVisualBackend Backend;
    if (!TestTrue(TEXT("init ARS"),Backend.Initialize(World, FCaps(),Reason))) return false;
    ON_SCOPE_EXIT { Backend.Shutdown(); };
    FSnapshot Initial;
    for (int32 Revision=1; Revision<=2; ++Revision)
    {
        const FString File = FPaths::ProjectSavedDir()/TEXT("Central")/FString::Printf(TEXT("R2-%d.wms"),Revision);
        const FString Pin=Revision==1 ? TEXT("1544099f829ad4687d59516a3c581205f828e8d6a55ecc35cd6db87f0ab4f941")
            : TEXT("0b1c5722a960035435449d93881e4cab3ce2a81dc2ed2f2f7896f169d1e19e8d");
        FString Raw;
        TSharedPtr<FJsonObject> Document;
        if (!TestTrue(TEXT("pinned R2 test generation only"),CentralCopperTest::Verify(File,Pin) &&
            FFileHelper::LoadFileToString(Raw,*File) &&
            FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Raw),Document) && Document.IsValid())) return false;
        FSnapshot Snap;
        Snap.WorldId=FString::Printf(TEXT("world:%s"),*World->GetName());
        Snap.Epoch=Document->GetIntegerField(TEXT("epoch"));
        Snap.Sequence=Document->GetObjectField(TEXT("transaction"))->GetIntegerField(TEXT("revision"));
        TestEqual(TEXT("expected revision"),Snap.Sequence,int64(Revision));
        double Mass=0., Energy=0.;
        for (const auto& Item:Document->GetObjectField(TEXT("payload"))->GetArrayField(TEXT("bodies")))
        {
            const auto Body=Item->AsObject();
            const auto Id=Body->GetStringField(TEXT("body_id"));
            const auto Role=Body->GetStringField(TEXT("role"));
            TestEqual(TEXT("copper"),Body->GetStringField(TEXT("material_id")),FString(TEXT("Copper")));
            Mass+=Body->GetNumberField(TEXT("mass_kg"));
            Energy+=Body->GetNumberField(TEXT("internal_energy_j"));
            if (Role==TEXT("Tombstone")) { Snap.Tombstones.Add(Id); continue; }
            if (Role==TEXT("Dust")) continue; // ledger only
            if (Role!=TEXT("Source") && Role!=TEXT("Side") && Role!=TEXT("Chip")) return false;
            auto& Spec=Snap.Entities.AddDefaulted_GetRef();
            Spec.EntityId=Id;
            Spec.VisualRevision=Revision;
            Spec.AllowedModes.Add(EMode::Individual);
            const auto& Pos=Body->GetObjectField(TEXT("transform"))->GetArrayField(TEXT("location_cm"));
            Spec.Transform=FTransform(FVector(Pos[0]->AsNumber(),Pos[1]->AsNumber(),Pos[2]->AsNumber()));
        }
        TestTrue(TEXT("mass including dust kg"),FMath::Abs(Mass-894.345093)<1e-9);
        TestEqual(TEXT("energy including dust J"),Energy,1300225660.);
        if (Revision==1) Initial=Snap;
        if (!TestTrue(TEXT("apply stored revision"),Backend.ApplySnapshot(Snap,Reason))) return false;
        Backend.Flush(0);
        TestEqual(TEXT("non-dust visual proxies"),Backend.GetActiveVisualCount(),Revision==1?1:3);
        TestTrue(TEXT("read only"),CentralCopperTest::Verify(File,Pin));
    }
    TestTrue(TEXT("root tombstoned"),Backend.IsTombstoned(TEXT("TT5_Copper")));
    Initial.Sequence=3;
    TestFalse(TEXT("old body cannot return"),Backend.ApplySnapshot(Initial,Reason));
    TestEqual(TEXT("explicit refusal"),Reason,FString(TEXT("TOMBSTONED_NO_REGEN")));
    return true;
}
#endif
