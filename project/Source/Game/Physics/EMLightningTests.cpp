// C2/EM1b gate tests: the canonical Lightning spell injects a current impulse
// into the EM network (UEMNetworkSubsystem::InjectCurrent) instead of dealing
// instant damage. Fixture mirrors the green EM1 integration test
// (EMNetworkTests.cpp, Game.Physics.EM.ContactGraphCurrent): scene-frame
// stepping, ++GFrameCounter, dt = 0.1, unique world names, explicit root
// components. Deliberate deviation from skill idiom 7: the transient world
// never BeginPlays — World->BeginPlay activates the engine Buoyancy tickable
// world subsystem and crashes World->Tick (run-20261121-172529); the thermal
// and EM subsystems are driven manually (PropagateHeat/StepNetwork).

#include "Physics/EMLightningTests.h"
#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"
#include "Physics/EMNetworkSubsystem.h"
#include "Materials/MaterialStateComponent.h"
#include "Materials/ThermalPropagationSubsystem.h"
#include "Magic/CanonicalSpells.h"
#include "Runes/ResonanceComponent.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/EngineBaseTypes.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Actor.h"
#include "Physics/Experimental/PhysScene_Chaos.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	// RAII physics-enabled test world (green EM1 fixture): explicit
	// InitializationValues, TStrongObjectPtr root, registered FWorldContext,
	// DestroyWorld before DestroyWorldContext. No BeginPlay.
	struct FEMLightningWorldFixture
	{
		TStrongObjectPtr<UWorld> World;

		bool Create()
		{
			// Idiom 6: unique world name (NAME_None is fatal).
			const FName WorldName(*FString::Printf(TEXT("EMLightningWorld_%s"), *FGuid::NewGuid().ToString()));
			const UWorld::InitializationValues Settings = UWorld::InitializationValues()
				.AllowAudioPlayback(false)
				.CreatePhysicsScene(true)
				.CreateNavigation(false)
				.CreateAISystem(false)
				.ShouldSimulatePhysics(true);
			World.Reset(UWorld::CreateWorld(EWorldType::Game, false, WorldName,
				GetTransientPackage(), false, GMaxRHIFeatureLevel, &Settings));
			if (!World.IsValid())
			{
				return false;
			}
			if (GEngine)
			{
				FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
				Context.SetCurrentWorld(World.Get());
			}
			return true;
		}

		void TickWorld(float Dt)
		{
			UWorld* W = World.Get();
			FChaosScene* Scene = W->GetPhysicsScene();
			const FVector Gravity(0.f, 0.f, -981.f);
			// Idiom 2: timers tick only once per session without this.
			++GFrameCounter;
			W->Tick(LEVELTICK_All, Dt);
			if (Scene)
			{
				// Idiom 1: bare World->Tick does not step the Chaos solver.
				Scene->SetUpForFrame(&Gravity, Dt, 0.f, 1.f, Dt, 1, false);
				Scene->StartFrame();
				Scene->WaitPhysScenes();
				Scene->EndFrame();
				Scene->WaitSolverTasks();
			}
		}

		void Destroy()
		{
			if (World.IsValid())
			{
				World->DestroyWorld(false);
				if (GEngine)
				{
					GEngine->DestroyWorldContext(World.Get());
				}
				World.Reset();
			}
		}
	};

	// Idiom 8 (green-fixture idiom): fresh Movable UBoxComponent configured
	// BEFORE RegisterComponent. MaterialStateComponent::OnRegister feeds the
	// thermal body registry (RegisterMaterial), no explicit re-register needed.
	template<typename ActorType>
	ActorType* EMLightningSpawnBlock(UWorld* World, const FVector& Location, const FVector& HalfExtentCm, const FMaterialProfile& Profile, bool bSimulate, bool bWithMaterial)
	{
		ActorType* Block = World->SpawnActor<ActorType>();
		if (!Block)
		{
			return nullptr;
		}
		UBoxComponent* Shape = NewObject<UBoxComponent>(Block);
		Block->SetRootComponent(Shape);
		Shape->SetBoxExtent(HalfExtentCm);
		Shape->SetMobility(EComponentMobility::Movable);
		Shape->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
		Shape->SetCollisionObjectType(ECC_PhysicsBody);
		Shape->SetCollisionResponseToAllChannels(ECR_Block);
		Shape->RegisterComponent();
		Block->SetActorLocation(Location);
		if (bSimulate)
		{
			Shape->SetSimulatePhysics(true);
		}
		if (bWithMaterial)
		{
			UMaterialStateComponent* Material = NewObject<UMaterialStateComponent>(Block);
			Material->Profile = Profile;
			Block->AddInstanceComponent(Material);
			Material->RegisterComponent();
		}
		return Block;
	}

	// Caster with a resonance pool big enough for the canonical Lightning cost.
	// Spawned in the fixture world so ApplyCanonicalSpell can reach the world's
	// EM subsystem; root has no collision and sits far from the contact stack.
	AActor* EMLightningSpawnCaster(UWorld* World)
	{
		AActor* Caster = World->SpawnActor<AActor>();
		if (!Caster)
		{
			return nullptr;
		}
		UBoxComponent* Root = NewObject<UBoxComponent>(Caster);
		Caster->SetRootComponent(Root);
		Root->SetMobility(EComponentMobility::Movable);
		Root->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Root->RegisterComponent();
		Caster->SetActorLocation(FVector(5000.f, 5000.f, 500.f));
		UResonanceComponent* Resonance = NewObject<UResonanceComponent>(Caster);
		Caster->AddInstanceComponent(Resonance);
		Resonance->DebugSetStateForTesting(1000.f, 0.f);
		return Caster;
	}

	// Ground sink: Soil class is pinned to V = 0 by the EM network.
	FMaterialProfile EMLightningSoilProfile()
	{
		FMaterialProfile Profile = MakeStoneProfile();
		Profile.MaterialName = FName(TEXT("Soil"));
		Profile.ElectricalConductivity = 1.f;
		return Profile;
	}

	bool EMLightningHasContact(const TArray<FMaterialContactEdgeView>& Edges, const UMaterialStateComponent* X, const UMaterialStateComponent* Y)
	{
		for (const FMaterialContactEdgeView& Edge : Edges)
		{
			if ((Edge.A == X && Edge.B == Y) || (Edge.A == Y && Edge.B == X))
			{
				return Edge.AreaM2 > 0.f;
			}
		}
		return false;
	}
}

// LightningInjects: cast the canonical Lightning spell at an Iron conductor
// resting on grounded Soil. The injection must show up in the EM subsystem
// (node potential rises, current flows through the real contact) and the
// spell code must deal no instant damage.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMLightningInjectsTest, "Game.Physics.EM.LightningInjects", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMLightningInjectsTest::RunTest(const FString& Parameters)
{
	FEMLightningWorldFixture Fixture;
	if (!Fixture.Create())
	{
		AddError(TEXT("failed to create transient test world"));
		return false;
	}
	UWorld* World = Fixture.World.Get();
	UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
	UEMNetworkSubsystem* EMNetwork = World->GetSubsystem<UEMNetworkSubsystem>();
	if (!Thermal || !EMNetwork)
	{
		AddError(TEXT("material/EM world subsystems missing"));
		Fixture.Destroy();
		return false;
	}

	// Static floor slab (no material node), top surface at z = 0.
	AActor* Floor = EMLightningSpawnBlock<AActor>(World, FVector(0.f, 0.f, -50.f), FVector(1000.f, 1000.f, 50.f), MakeStoneProfile(), false, false);
	// Grounded Soil slab, then the Iron conductor target on top, faces touching.
	AActor* Soil = EMLightningSpawnBlock<AActor>(World, FVector(0.f, 0.f, 50.f), FVector(50.f), EMLightningSoilProfile(), true, true);
	AEMLightningDamageProbe* Target = EMLightningSpawnBlock<AEMLightningDamageProbe>(World, FVector(0.f, 0.f, 150.f), FVector(50.f), MakeIronProfile(), true, true);
	if (!Floor || !Soil || !Target)
	{
		AddError(TEXT("stack spawn failed"));
		Fixture.Destroy();
		return false;
	}
	Target->OnTakeAnyDamage.AddDynamic(Target, &AEMLightningDamageProbe::HandleAnyDamage);

	// Green-fixture idiom: PropagateHeat registers the Chaos sim callback before
	// stepping and drains contact batches into the graph afterwards. No
	// BeginPlay -> no subsystem timer does this for us.
	Thermal->PropagateHeat();

	// Idiom 3: fixed dt = 0.1. Settle so resting contacts enter the graph.
	const float Dt = 0.1f;
	for (int32 Step = 0; Step < 40; ++Step)
	{
		Fixture.TickWorld(Dt);
	}
	Thermal->PropagateHeat();

	if (Thermal->GetRegisteredBodyCount() < 2)
	{
		AddError(FString::Printf(TEXT("contact graph registered only %d bodies"), Thermal->GetRegisteredBodyCount()));
		Fixture.Destroy();
		return false;
	}
	UMaterialStateComponent* TargetMaterial = Target->FindComponentByClass<UMaterialStateComponent>();
	UMaterialStateComponent* SoilMaterial = Soil->FindComponentByClass<UMaterialStateComponent>();
	const TArray<FMaterialContactEdgeView> Edges = Thermal->GetContactEdges();
	if (!EMLightningHasContact(Edges, TargetMaterial, SoilMaterial))
	{
		AddError(FString::Printf(TEXT("target-ground contact missing from graph (edges=%d)"), Edges.Num()));
		Fixture.Destroy();
		return false;
	}

	AActor* Caster = EMLightningSpawnCaster(World);
	if (!Caster)
	{
		AddError(TEXT("caster spawn failed"));
		Fixture.Destroy();
		return false;
	}
	if (!TestTrue(TEXT("Lightning cast applies"), FCanonicalSpells::ApplyCanonicalSpell(Caster, TEXT("Lightning"), Target)))
	{
		Fixture.Destroy();
		return false;
	}

	float InputA=0.f,InputS=0.f;
    EMNetwork->ReadInjection(Target,InputA,InputS);
    TestTrue(TEXT("impulse pending"),InputA>0.f && InputS==.1f);
    TestTrue(TEXT("idempotent restore replaces instead of adding"),EMNetwork->RestoreInjection(Target,InputA,InputS));
    TestFalse(TEXT("invalid pending source rejected"),EMNetwork->RestoreInjection(Target,InputA,-1.f));
    TestFalse(TEXT("invalid contact delay rejected"),EMNetwork->RestoreInjection(Target,InputA,InputS,.36f));
    TestFalse(TEXT("empty source cannot wait for contact"),UEMNetworkSubsystem::ValidInjection(0.f,0.f,.1f));
    // Half-step keeps the 0.1 s impulse window active regardless of the
	// subsystem's decrement ordering; no BeginPlay -> no timer consumes it.
	EMNetwork->StepNetwork(0.05f);

	float LeftA=0.f,LeftS=0.f;
    float WaitS=-1.f;
    EMNetwork->ReadInjection(Target,LeftA,LeftS,&WaitS);
    TestEqual(TEXT("running pulse does not request another contact"),WaitS,0.f);
    TestTrue(TEXT("single source after restore"),LeftA==InputA && LeftS==.05f);
    const FVector Mid=(Target->GetActorLocation()+Soil->GetActorLocation())*.5;
    const FVector Probe=Mid+FVector(100.,0.,0.);
    const FVector B=EMNetwork->SampleMagneticTesla(Probe,nullptr);
    TestTrue(TEXT("current generates transverse field"),!B.ContainsNaN() && B.Size()>0. &&
        FVector::DotProduct(B,FVector::CrossProduct(Soil->GetActorLocation()-Target->GetActorLocation(),Probe-Mid))>0.);
    TestTrue(TEXT("self field excluded"),EMNetwork->SampleMagneticTesla(Probe,Target).IsZero());
    TestTrue(TEXT("target survives the cast"), IsValid(Target));
	TestEqual(TEXT("spell code dealt no instant damage"), Target->ReceivedDamage, 0.f, 1e-6f);
	TestTrue(TEXT("injection raised the target node potential"), EMNetwork->GetNodePotential(Target) > 0.f);
	TestTrue(TEXT("injection current flows through the real target-ground contact"), EMNetwork->GetContactCurrent(Target, Soil) > 0.f);

	Fixture.Destroy();
	return true;
}

// LightningGrounds: cast Lightning at the top of an Iron -> Copper -> Soil
// stack. The injected current must flow through both real contacts into the
// grounded Soil node (pinned to 0 V) via the network.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEMLightningGroundsTest, "Game.Physics.EM.LightningGrounds", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEMLightningGroundsTest::RunTest(const FString& Parameters)
{
	FEMLightningWorldFixture Fixture;
	if (!Fixture.Create())
	{
		AddError(TEXT("failed to create transient test world"));
		return false;
	}
	UWorld* World = Fixture.World.Get();
	UThermalPropagationSubsystem* Thermal = World->GetSubsystem<UThermalPropagationSubsystem>();
	UEMNetworkSubsystem* EMNetwork = World->GetSubsystem<UEMNetworkSubsystem>();
	if (!Thermal || !EMNetwork)
	{
		AddError(TEXT("material/EM world subsystems missing"));
		Fixture.Destroy();
		return false;
	}

	AActor* Floor = EMLightningSpawnBlock<AActor>(World, FVector(0.f, 0.f, -50.f), FVector(1000.f, 1000.f, 50.f), MakeStoneProfile(), false, false);
	// Vertical stack, faces touching, gravity presses the contacts:
	// Soil (ground sink) -> Copper -> Iron (Lightning target).
	AActor* Soil = EMLightningSpawnBlock<AActor>(World, FVector(0.f, 0.f, 50.f), FVector(50.f), EMLightningSoilProfile(), true, true);
	AActor* Copper = EMLightningSpawnBlock<AActor>(World, FVector(0.f, 0.f, 150.f), FVector(50.f), MakeCopperProfile(), true, true);
	AActor* Iron = EMLightningSpawnBlock<AActor>(World, FVector(0.f, 0.f, 250.f), FVector(50.f), MakeIronProfile(), true, true);
	if (!Floor || !Soil || !Copper || !Iron)
	{
		AddError(TEXT("stack spawn failed"));
		Fixture.Destroy();
		return false;
	}

	Thermal->PropagateHeat();
	const float Dt = 0.1f;
	for (int32 Step = 0; Step < 40; ++Step)
	{
		Fixture.TickWorld(Dt);
	}
	Thermal->PropagateHeat();

	if (Thermal->GetRegisteredBodyCount() < 3)
	{
		AddError(FString::Printf(TEXT("contact graph registered only %d bodies"), Thermal->GetRegisteredBodyCount()));
		Fixture.Destroy();
		return false;
	}
	UMaterialStateComponent* SoilMaterial = Soil->FindComponentByClass<UMaterialStateComponent>();
	UMaterialStateComponent* CopperMaterial = Copper->FindComponentByClass<UMaterialStateComponent>();
	UMaterialStateComponent* IronMaterial = Iron->FindComponentByClass<UMaterialStateComponent>();
	const TArray<FMaterialContactEdgeView> Edges = Thermal->GetContactEdges();
	if (!EMLightningHasContact(Edges, IronMaterial, CopperMaterial) || !EMLightningHasContact(Edges, CopperMaterial, SoilMaterial))
	{
		AddError(FString::Printf(TEXT("stack contacts missing from graph (edges=%d)"), Edges.Num()));
		Fixture.Destroy();
		return false;
	}

	AActor* Caster = EMLightningSpawnCaster(World);
	if (!Caster)
	{
		AddError(TEXT("caster spawn failed"));
		Fixture.Destroy();
		return false;
	}
	if (!TestTrue(TEXT("Lightning cast applies"), FCanonicalSpells::ApplyCanonicalSpell(Caster, TEXT("Lightning"), Iron)))
	{
		Fixture.Destroy();
		return false;
	}

	// Half-step: impulse window still active, injection drives the solve.
	EMNetwork->StepNetwork(0.05f);

	TestTrue(TEXT("injected current flows Iron->Copper"), EMNetwork->GetContactCurrent(Iron, Copper) > 0.f);
	TestTrue(TEXT("injected current reaches grounded Soil through the network"), EMNetwork->GetContactCurrent(Copper, Soil) > 0.f);
	TestEqual(TEXT("Soil node grounded at 0 V"), EMNetwork->GetNodePotential(Soil), 0.f, 1e-3f);
	TestTrue(TEXT("Copper node rises above ground"), EMNetwork->GetNodePotential(Copper) > 0.f);
	TestTrue(TEXT("Iron node above Copper"), EMNetwork->GetNodePotential(Iron) > EMNetwork->GetNodePotential(Copper));

	Fixture.Destroy();
	return true;
}
