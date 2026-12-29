// ARS-01-NATIVE-CLOSURE deterministic matched A/B scene specification.
// Pure test-only data/generator; compiled only with WITH_DEV_AUTOMATION_TESTS.
// Mirrored byte-for-byte in tools/ars/ars_closure_scenes.py (FNV-1a 64 identity).
#pragma once

#include "CoreMinimal.h"
#include <initializer_list>

#if WITH_DEV_AUTOMATION_TESTS

namespace ArsNativeBenchmark
{
    static const int32 CanonicalSeed = 1337;
    static const uint64 LcgA = 1103515245ULL;
    static const uint64 LcgC = 12345ULL;
    static const uint64 LcgMask = 0x7FFFFFFFULL;
    static const uint64 FnvOffset = 14695981039346656037ULL;
    static const uint64 FnvPrime = 1099511628211ULL;

    struct FPlacementInt
    {
        int32 Index = 0;
        int32 X = 0;
        int32 Y = 0;
        int32 Z = 0;
        int32 Pitch = 0;
        int32 Yaw = 0;
        int32 Roll = 0;
        int32 ScaleMilli = 1000;

        FVector LocationCm() const { return FVector(static_cast<float>(X), static_cast<float>(Y), static_cast<float>(Z)); }
        FRotator Rotation() const { return FRotator(static_cast<float>(Pitch), static_cast<float>(Yaw), static_cast<float>(Roll)); }
        FVector Scale() const
        {
            const float Value = static_cast<float>(ScaleMilli) / 1000.0f;
            return FVector(Value, Value, Value);
        }
        FTransform Transform() const { return FTransform(Rotation(), LocationCm(), Scale()); }
    };

    struct FCaseSpec
    {
        FString SceneId;
        FString CaseId;
        FString Kind; // empty | primitive_actor | ism | hism | dynamic_proxy_mock
        FString Representation;
        int32 Actors = 0;
        int32 Instances = 0;
        int32 Entities = 0;
        int32 PlacementCount = 0;
        bool bSkippedCap = false;
        FString SkipReason;
        TArray<FString> Cameras;
    };

    struct FCameraSpec
    {
        FString CameraId;
        double LocationX = 0.0;
        double LocationY = 0.0;
        double LocationZ = 0.0;
        double LookAtX = 0.0;
        double LookAtY = 0.0;
        double LookAtZ = 0.0;
        float FovDeg = 60.0f;
        float AspectRatio = 16.0f / 9.0f;
    };

    struct FTrajectoryKeyframe
    {
        double TimeS = 0.0;
        FString CameraId;
    };

    struct FTrajectorySpec
    {
        FString TrajectoryId;
        TArray<FTrajectoryKeyframe> Keyframes;
    };

    inline FString FormatFnv64(uint64 Hash)
    {
        return FString::Printf(TEXT("%08x%08x"), static_cast<uint32>(Hash >> 32), static_cast<uint32>(Hash & 0xFFFFFFFFULL));
    }

    inline int32 SceneSalt(const FString& SceneId)
    {
        if (SceneId == TEXT("S0_CALIBRATION_EMPTY")) { return 0; }
        if (SceneId == TEXT("S1_NATURAL_ASSETS")) { return 100; }
        if (SceneId == TEXT("S2_INDUSTRIAL_METAL")) { return 200; }
        if (SceneId == TEXT("S3_MUTABLE_MOCK")) { return 300; }
        return -1;
    }

    inline uint64 NextLcg(uint64 State)
    {
        return (LcgA * State + LcgC) & LcgMask;
    }

    static const int32 PlacementTilingStepCm = 4100;
    static const int32 PlacementTilingColumns = 16;

    // Exact 64-point prefix from Game/docs/ars/benchmark/placements_reference.json
    // (all scenes share identical reference points; spec v2 placement_scope).
    inline const TArray<FIntVector>& GetReferencePlacementPoints()
    {
        static const TArray<FIntVector> Points = {
            FIntVector(-1266, 527, 68), FIntVector(-443, 858, 83), FIntVector(-1432, -223, 118), FIntVector(-25, 1108, 77),
            FIntVector(-1422, 323, 160), FIntVector(1689, -1410, 135), FIntVector(12, -1611, 66), FIntVector(-1189, -1896, 9),
            FIntVector(-522, 1367, 164), FIntVector(-1651, 546, 99), FIntVector(1872, -119, 62), FIntVector(1487, 412, 197),
            FIntVector(-1126, -693, 192), FIntVector(1473, 1094, 15), FIntVector(-1676, -1347, 10), FIntVector(-957, 1056, 41),
            FIntVector(190, 1215, 164), FIntVector(885, -1622, 67), FIntVector(1720, -463, 86), FIntVector(-617, -604, 165),
            FIntVector(130, 147, 192), FIntVector(-951, -626, 79), FIntVector(1436, 357, 34), FIntVector(-85, -120, 161),
            FIntVector(294, 391, 100), FIntVector(-931, 882, 3), FIntVector(-448, -679, 198), FIntVector(1215, 44, 173),
            FIntVector(970, -709, 88), FIntVector(-559, -554, 151), FIntVector(-1212, -1203, 82), FIntVector(-1709, -1232, 9),
            FIntVector(-1202, 623, 12), FIntVector(-315, 410, 59), FIntVector(1704, 609, 190), FIntVector(-1785, -1196, 69),
            FIntVector(-1710, 835, 192), FIntVector(-1511, -322, 119), FIntVector(-1652, 181, 90), FIntVector(-1413, 1400, 113),
            FIntVector(-1706, 1367, 12), FIntVector(845, 290, 187), FIntVector(-624, 1961, 78), FIntVector(-1233, -836, 85),
            FIntVector(570, -1653, 176), FIntVector(-1727, 1478, 119), FIntVector(756, 157, 10), FIntVector(-125, 640, 89),
            FIntVector(-546, -865, 132), FIntVector(-907, -1430, 107), FIntVector(1080, 273, 78), FIntVector(-1449, 1540, 165),
            FIntVector(482, -1005, 80), FIntVector(1545, -370, 79), FIntVector(1372, 773, 170), FIntVector(-1173, -1272, 49),
            FIntVector(-1882, 1607, 132), FIntVector(-355, 370, 155), FIntVector(-1600, 1305, 126), FIntVector(1343, -596, 157),
            FIntVector(1290, 1051, 24), FIntVector(-1167, -1578, 143), FIntVector(-252, -371, 178), FIntVector(19, -1232, 89),
        };
        return Points;
    }

    inline TArray<FPlacementInt> GeneratePlacements(const FString& SceneId, int32 Count)
    {
        TArray<FPlacementInt> Out;
        if (SceneSalt(SceneId) < 0 || Count < 0)
        {
            return Out;
        }
        const TArray<FIntVector>& ReferencePoints = GetReferencePlacementPoints();
        Out.Reserve(Count);
        for (int32 Index = 0; Index < Count; ++Index)
        {
            const FIntVector& Base = ReferencePoints[Index % 64];
            const int32 Tile = Index / 64;
            const int32 TileX = Tile % PlacementTilingColumns;
            const int32 TileY = Tile / PlacementTilingColumns;
            FPlacementInt P;
            P.Index = Index;
            P.X = Base.X + TileX * PlacementTilingStepCm;
            P.Y = Base.Y + TileY * PlacementTilingStepCm;
            P.Z = Base.Z;
            P.Pitch = 0;
            P.Yaw = 0;
            P.Roll = 0;
            P.ScaleMilli = 1000;
            Out.Add(P);
        }
        return Out;
    }

    inline void FnvInt32(uint64& Hash, int32 Value)
    {
        const uint32 Bits = static_cast<uint32>(Value);
        for (int32 ByteIndex = 0; ByteIndex < 4; ++ByteIndex)
        {
            const uint8 Byte = static_cast<uint8>((Bits >> (8 * ByteIndex)) & 0xFFu);
            Hash ^= static_cast<uint64>(Byte);
            Hash *= FnvPrime;
        }
    }

    inline FString PlacementDigest(const TArray<FPlacementInt>& Placements)
    {
        uint64 Hash = FnvOffset;
        for (const FPlacementInt& P : Placements)
        {
            FnvInt32(Hash, P.Index);
            FnvInt32(Hash, P.X);
            FnvInt32(Hash, P.Y);
            FnvInt32(Hash, P.Z);
            FnvInt32(Hash, P.Pitch);
            FnvInt32(Hash, P.Yaw);
            FnvInt32(Hash, P.Roll);
            FnvInt32(Hash, P.ScaleMilli);
            FnvInt32(Hash, P.ScaleMilli);
            FnvInt32(Hash, P.ScaleMilli);
        }
        return FormatFnv64(Hash);
    }

    inline FCaseSpec MakeCase(const TCHAR* SceneId, const TCHAR* CaseId, const TCHAR* Kind, const TCHAR* Representation,
        int32 Actors, int32 Instances, int32 Entities, bool bSkipped, const TCHAR* SkipReason,
        std::initializer_list<const TCHAR*> Cameras)
    {
        FCaseSpec C;
        C.SceneId = SceneId;
        C.CaseId = CaseId;
        C.Kind = Kind;
        C.Representation = Representation;
        C.Actors = Actors;
        C.Instances = Instances;
        C.Entities = Entities;
        C.PlacementCount = Actors > 1 ? Actors : (Instances > 0 ? Instances : Entities);
        C.bSkippedCap = bSkipped;
        C.SkipReason = SkipReason ? SkipReason : TEXT("");
        for (const TCHAR* Cam : Cameras)
        {
            C.Cameras.Add(Cam);
        }
        return C;
    }

    inline const TArray<FCaseSpec>& GetBenchmarkCases()
    {
        static const TArray<FCaseSpec> Cases = {
            MakeCase(TEXT("S0_CALIBRATION_EMPTY"), TEXT("S0_A_empty"), TEXT("empty"), TEXT("empty"), 0, 0, 0, false, nullptr, { TEXT("cam_s0_fixed") }),
            MakeCase(TEXT("S0_CALIBRATION_EMPTY"), TEXT("S0_B_actors10"), TEXT("primitive_actor"), TEXT("StaticMeshComponent_individual_Cube"), 10, 0, 0, false, nullptr, { TEXT("cam_s0_fixed") }),
            MakeCase(TEXT("S0_CALIBRATION_EMPTY"), TEXT("S0_C_ism10"), TEXT("ism"), TEXT("InstancedStaticMeshComponent_Cube"), 1, 10, 0, false, nullptr, { TEXT("cam_s0_fixed") }),
            MakeCase(TEXT("S1_NATURAL_ASSETS"), TEXT("S1_A_actors_1k"), TEXT("primitive_actor"), TEXT("StaticMeshComponent_individual_Cube"), 1000, 0, 0, false, nullptr, { TEXT("cam_near"), TEXT("cam_mid"), TEXT("cam_far") }),
            MakeCase(TEXT("S1_NATURAL_ASSETS"), TEXT("S1_B_ism_1k"), TEXT("ism"), TEXT("InstancedStaticMeshComponent_Cube"), 1, 1000, 0, false, nullptr, { TEXT("cam_near"), TEXT("cam_mid"), TEXT("cam_far") }),
            MakeCase(TEXT("S1_NATURAL_ASSETS"), TEXT("S1_C_hism_1k"), TEXT("hism"), TEXT("HierarchicalInstancedStaticMeshComponent_Cube"), 1, 1000, 0, false, nullptr, { TEXT("cam_near"), TEXT("cam_mid"), TEXT("cam_far") }),
            MakeCase(TEXT("S1_NATURAL_ASSETS"), TEXT("S1_D_ism_10k"), TEXT("ism"), TEXT("InstancedStaticMeshComponent_Cube"), 1, 10000, 0, false, nullptr, { TEXT("cam_near"), TEXT("cam_mid"), TEXT("cam_far") }),
            MakeCase(TEXT("S1_NATURAL_ASSETS"), TEXT("S1_E_ism_50k"), TEXT("ism"), TEXT("InstancedStaticMeshComponent_Cube"), 1, 50000, 0, false, nullptr, { TEXT("cam_near"), TEXT("cam_mid"), TEXT("cam_far") }),
            MakeCase(TEXT("S1_NATURAL_ASSETS"), TEXT("S1_A_actors_10k"), TEXT("primitive_actor"), TEXT("StaticMeshComponent_individual_Cube"), 10000, 0, 0, true, TEXT("SKIPPED_CAP: max_uobject_actors=1200"), { TEXT("cam_near"), TEXT("cam_mid"), TEXT("cam_far") }),
            MakeCase(TEXT("S2_INDUSTRIAL_METAL"), TEXT("S2_A_actors200"), TEXT("primitive_actor"), TEXT("StaticMeshComponent_individual_Cube"), 200, 0, 0, false, nullptr, { TEXT("cam_near"), TEXT("cam_mid") }),
            MakeCase(TEXT("S2_INDUSTRIAL_METAL"), TEXT("S2_B_ism200"), TEXT("ism"), TEXT("InstancedStaticMeshComponent_Cube"), 1, 200, 0, false, nullptr, { TEXT("cam_near"), TEXT("cam_mid") }),
            MakeCase(TEXT("S2_INDUSTRIAL_METAL"), TEXT("S2_C_hism200"), TEXT("hism"), TEXT("HierarchicalInstancedStaticMeshComponent_Cube"), 1, 200, 0, false, nullptr, { TEXT("cam_near"), TEXT("cam_mid") }),
            MakeCase(TEXT("S3_MUTABLE_MOCK"), TEXT("S3_A_direct"), TEXT("dynamic_proxy_mock"), TEXT("individual_render_only_proxy"), 12, 0, 12, false, nullptr, { TEXT("cam_near"), TEXT("cam_far") }),
            MakeCase(TEXT("S3_MUTABLE_MOCK"), TEXT("S3_B_swap"), TEXT("dynamic_proxy_mock"), TEXT("render_only_proxy_swap_mock"), 12, 0, 12, false, nullptr, { TEXT("cam_near"), TEXT("cam_far") }),
        };
        return Cases;
    }

    inline const FCaseSpec* FindCase(const FString& CaseId)
    {
        for (const FCaseSpec& Case : GetBenchmarkCases())
        {
            if (Case.CaseId == CaseId)
            {
                return &Case;
            }
        }
        return nullptr;
    }

    inline const TArray<FCameraSpec>& GetBenchmarkCameras()
    {
        static const TArray<FCameraSpec> Cameras = {
            { TEXT("cam_s0_fixed"), -1200.0, 0.0, 350.0, 0.0, 0.0, 50.0, 60.0f, 16.0f / 9.0f },
            { TEXT("cam_near"), -900.0, -200.0, 220.0, 0.0, 0.0, 80.0, 60.0f, 16.0f / 9.0f },
            { TEXT("cam_mid"), -3500.0, -500.0, 450.0, 0.0, 0.0, 80.0, 60.0f, 16.0f / 9.0f },
            { TEXT("cam_far"), -9000.0, -1000.0, 800.0, 0.0, 0.0, 80.0, 60.0f, 16.0f / 9.0f },
        };
        return Cameras;
    }

    inline bool FindCamera(const FString& CameraId, FCameraSpec& Out)
    {
        for (const FCameraSpec& Cam : GetBenchmarkCameras())
        {
            if (Cam.CameraId == CameraId)
            {
                Out = Cam;
                return true;
            }
        }
        return false;
    }

    inline const TArray<FTrajectorySpec>& GetBenchmarkTrajectories()
    {
        static const TArray<FTrajectorySpec> Trajectories = {
            { TEXT("traverse_near_mid_far"), {
                { 0.0, TEXT("cam_near") }, { 10.0, TEXT("cam_mid") }, { 20.0, TEXT("cam_far") } } },
            { TEXT("cold_far_near_teleport"), {
                { 0.0, TEXT("cam_far") }, { 1.0, TEXT("cam_near") } } },
        };
        return Trajectories;
    }

    inline const FTrajectorySpec* FindTrajectory(const FString& TrajectoryId)
    {
        for (const FTrajectorySpec& Traj : GetBenchmarkTrajectories())
        {
            if (Traj.TrajectoryId == TrajectoryId)
            {
                return &Traj;
            }
        }
        return nullptr;
    }

    inline bool SampleTrajectory(const FString& TrajectoryId, double TimeS, FCameraSpec& OutCamera)
    {
        const FTrajectorySpec* Traj = FindTrajectory(TrajectoryId);
        if (!Traj || Traj->Keyframes.Num() == 0)
        {
            return false;
        }
        const FTrajectoryKeyframe& First = Traj->Keyframes[0];
        const FTrajectoryKeyframe& Last = Traj->Keyframes.Last();
        if (TimeS <= First.TimeS)
        {
            return FindCamera(First.CameraId, OutCamera);
        }
        if (TimeS >= Last.TimeS)
        {
            return FindCamera(Last.CameraId, OutCamera);
        }
        for (const FTrajectoryKeyframe& Key : Traj->Keyframes)
        {
            if (TimeS == Key.TimeS)
            {
                return FindCamera(Key.CameraId, OutCamera);
            }
        }
        for (int32 Index = 0; Index + 1 < Traj->Keyframes.Num(); ++Index)
        {
            const FTrajectoryKeyframe& A = Traj->Keyframes[Index];
            const FTrajectoryKeyframe& B = Traj->Keyframes[Index + 1];
            if (TimeS >= A.TimeS && TimeS <= B.TimeS)
            {
                FCameraSpec CamA, CamB;
                if (!FindCamera(A.CameraId, CamA) || !FindCamera(B.CameraId, CamB))
                {
                    return false;
                }
                const double Alpha = (B.TimeS > A.TimeS) ? ((TimeS - A.TimeS) / (B.TimeS - A.TimeS)) : 0.0;
                OutCamera = CamA;
                OutCamera.CameraId = FString::Printf(TEXT("interp:%s->%s"), *A.CameraId, *B.CameraId);
                OutCamera.LocationX = CamA.LocationX + (CamB.LocationX - CamA.LocationX) * Alpha;
                OutCamera.LocationY = CamA.LocationY + (CamB.LocationY - CamA.LocationY) * Alpha;
                OutCamera.LocationZ = CamA.LocationZ + (CamB.LocationZ - CamA.LocationZ) * Alpha;
                OutCamera.LookAtX = CamA.LookAtX + (CamB.LookAtX - CamA.LookAtX) * Alpha;
                OutCamera.LookAtY = CamA.LookAtY + (CamB.LookAtY - CamA.LookAtY) * Alpha;
                OutCamera.LookAtZ = CamA.LookAtZ + (CamB.LookAtZ - CamA.LookAtZ) * Alpha;
                return true;
            }
        }
        return false;
    }
}

#endif // WITH_DEV_AUTOMATION_TESTS
