#include "Terrain/StTerrainTreeAim.h"
#include "Terrain/StTerrainWorld.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Terrain/StTerrainLod.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace StTerrainTreeAim
{
    // Intersect a finite upright trunk in mesh space, including its end caps.
    static bool Trunk(const FVector& A, const FVector& D, const FBox& Bounds, double& T)
    {
        const double H = Bounds.Max.Z - Bounds.Min.Z;
        if (H <= UE_SMALL_NUMBER) return false;
        const double R = H * .05;
        const double Q = D.SizeSquared2D();
        const double C = A.SizeSquared2D() - R * R;
        double Lo = 0., Hi = 1.;
        if (Q > UE_SMALL_NUMBER)
        {
            const double B = A.X * D.X + A.Y * D.Y;
            const double Disc = B * B - Q * C;
            if (Disc < 0.) return false;
            const double Root = FMath::Sqrt(Disc);
            Lo = FMath::Max(Lo, (-B - Root) / Q);
            Hi = FMath::Min(Hi, (-B + Root) / Q);
        }
        else if (C > 0.) return false;
        if (FMath::Abs(D.Z) > UE_SMALL_NUMBER)
        {
            const double P = (Bounds.Min.Z - A.Z) / D.Z;
            const double S = (Bounds.Max.Z - A.Z) / D.Z;
            Lo = FMath::Max(Lo, FMath::Min(P, S));
            Hi = FMath::Min(Hi, FMath::Max(P, S));
        }
        else if (A.Z < Bounds.Min.Z || A.Z > Bounds.Max.Z) return false;
        T = Lo;
        return Lo <= Hi;
    }

    bool Trace(const AStTerrainWorld& Terrain, const FVector& Start, const FVector& End, FTarget& Out)
    {
        Out = FTarget{};
        if (Start.ContainsNaN() || End.ContainsNaN() || Start.Equals(End)) return false;
        double Best = 1.;
        const FBox RayBox = FBox(Start.ComponentMin(End), Start.ComponentMax(End));
        for (int32 L = 0; L < Terrain.NumIsmLayers(); ++L)
        {
            FString Pool;
            StTerrain::ELodRing Ring{};
            int32 Count = 0;
            if (!Terrain.GetIsmLayerInfo(L, Pool, Ring, Count) || Pool != TEXT("tree")
                || Ring != StTerrain::ELodRing::Near) continue;
            auto* Mesh = Terrain.GetIsmComponent(L);
            if (!IsValid(Mesh) || !Mesh->GetStaticMesh() || !Mesh->IsVisible()) continue;
            const FBox Bounds = Mesh->GetStaticMesh()->GetBoundingBox();
            if (!RayBox.IntersectXY(Mesh->Bounds.GetBox().ExpandBy(Bounds.GetSize().Z))) continue;
            const FIntPoint Coord = Terrain.GetIsmChunkCoord(L);
            for (int32 I = 0; I < Count; ++I)
            {
                FTransform X;
                if (!Mesh->GetInstanceTransform(I, X, true) || X.GetScale3D().GetMin() <= UE_SMALL_NUMBER) continue;
                double T;
                if (!Trunk(X.InverseTransformPosition(Start), X.InverseTransformVector(End - Start), Bounds, T)
                    || T >= Best) continue;
                FTransform Local;
                if (!Mesh->GetInstanceTransform(I, Local, false)) continue;
                // Chunk-local XY survives rebasing, pooling and instance reorder.
                const FVector P = Local.GetLocation();
                Out.Id = Key(Terrain.Seed, Coord, P);
                Out.Transform = X;
                Out.Point = Start + (End - Start) * T;
                Out.Component = Mesh;
                Out.Index = I;
                Best = T;
            }
        }
        return Out.Index != INDEX_NONE;
    }

    static void Inspect(UWorld* World)
    {
        auto* PC = World ? World->GetFirstPlayerController() : nullptr;
        if (!PC) return;
        FVector Start;
        FRotator Rotation;
        PC->GetPlayerViewPoint(Start, Rotation);
        FVector End = Start + Rotation.Vector() * 3000.;
        FHitResult Hit;
        FCollisionQueryParams Params;
        Params.AddIgnoredActor(PC->GetPawn());
        if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params)) End = Hit.ImpactPoint;
        FTarget Target;
        for (TActorIterator<AStTerrainWorld> It(World); It; ++It)
        {
            if (Trace(**It, Start, End, Target)) break;
        }
        UE_LOG(LogTemp, Display, TEXT("TREE_AIM id=%s point=%s"),
            Target.Id.IsEmpty() ? TEXT("none") : *Target.Id, *Target.Point.ToString());
    }

    static FAutoConsoleCommandWithWorld InspectCommand(TEXT("Terra.TreeAim"),
        TEXT("Identify the nearby trunk under the crosshair."), FConsoleCommandWithWorldDelegate::CreateStatic(&Inspect));
}
