#include "WorldSimNative/WorldSimNativeWorldgen.h"

#include "WorldSimNative/WorldSimNativeCrypto.h"
#include "WorldSimNative/WorldSimNativeFaults.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace WorldSimNative
{
    namespace WsWorldgenDetail
    {
        int32_t GWsWorldgenFaultOrderCounter = 0;

        std::string JoinParts(const std::vector<std::string>& Parts)
        {
            std::string Out;
            for (size_t i = 0; i < Parts.size(); ++i)
            {
                if (i) Out.push_back('\x1f');
                Out += Parts[i];
            }
            return Out;
        }

        uint64_t HashU64(const std::vector<std::string>& Parts)
        {
            return WsCryptoBlake2bU64("wg\x1f" + JoinParts(Parts));
        }

        double Rand01(const std::vector<std::string>& Parts)
        {
            return static_cast<double>(HashU64(Parts) >> 11) / static_cast<double>(1ull << 53);
        }

        double Smooth(double T) { return T * T * T * (T * (T * 6.0 - 15.0) + 10.0); }

        double ValueNoise(double X, double Y, int32_t Seed, const std::string& Salt)
        {
            const double Xf = std::floor(X);
            const double Yf = std::floor(Y);
            const int64_t X0 = static_cast<int64_t>(Xf);
            const int64_t Y0 = static_cast<int64_t>(Yf);
            const double Fx = Smooth(X - Xf);
            const double Fy = Smooth(Y - Yf);
            const std::string SSeed = std::to_string(Seed);
            const double V00 = Rand01({SSeed, Salt, std::to_string(X0), std::to_string(Y0)});
            const double V10 = Rand01({SSeed, Salt, std::to_string(X0 + 1), std::to_string(Y0)});
            const double V01 = Rand01({SSeed, Salt, std::to_string(X0), std::to_string(Y0 + 1)});
            const double V11 = Rand01({SSeed, Salt, std::to_string(X0 + 1), std::to_string(Y0 + 1)});
            const double A = V00 + (V10 - V00) * Fx;
            const double B = V01 + (V11 - V01) * Fx;
            return A + (B - A) * Fy;
        }

        std::string StableId(const std::string& Prefix, const std::string& Namespace, const FWsJson& KeyObj)
        {
            const std::string Payload = Namespace + "\x1f" + WsCanonicalJsonOrEmpty(KeyObj);
            return Prefix + "_" + WsCryptoBlake2bHex(Payload, 16);
        }

        std::string StateHash(const FWsJson& State)
        {
            return WsCryptoBlake2bHex("state\x1f" + WsCanonicalJsonOrEmpty(State), 16);
        }

        FWsJson MakeCoordPair(int32_t A, int32_t B)
        {
            FWsJson Arr = FWsJson::MakeArray();
            Arr.Push(FWsJson::MakeInt(A));
            Arr.Push(FWsJson::MakeInt(B));
            return Arr;
        }

        FWsJson MakeCenterPair(double X, double Y)
        {
            FWsJson Arr = FWsJson::MakeArray();
            Arr.Push(FWsJson::MakeDouble(WsPythonRound(X, 6)));
            Arr.Push(FWsJson::MakeDouble(WsPythonRound(Y, 6)));
            return Arr;
        }
    }

    FWsWorldgenConfig WsWorldgenDefaultConfig() { return FWsWorldgenConfig(); }

    double WsWorldgenHashRand01(const std::string& SaltPrefix)
    {
        using namespace WsWorldgenDetail;
        return Rand01({SaltPrefix});
    }

    double WsWorldgenHeightAtM(double XM, double YM, int32_t Seed)
    {
        using namespace WsWorldgenDetail;
        struct FOctave { double Wavelength; double Amp; };
        const FOctave Octaves[3] = {{512.0, 0.55}, {128.0, 0.30}, {32.0, 0.15}};
        double Acc = 0.0;
        double Total = 0.0;
        for (int32_t Idx = 0; Idx < 3; ++Idx)
        {
            const std::string Salt = "h" + std::to_string(Idx);
            Acc += ValueNoise(XM / Octaves[Idx].Wavelength, YM / Octaves[Idx].Wavelength, Seed, Salt) * Octaves[Idx].Amp;
            Total += Octaves[Idx].Amp;
        }
        const double N = Acc / Total;
        return (N - 0.5) * WsWorldgenDefaultConfig().HeightAmplitudeM;
    }

    double WsWorldgenMoistureAtM(double XM, double YM, int32_t Seed)
    {
        using namespace WsWorldgenDetail;
        return ValueNoise(XM / 384.0, YM / 384.0, Seed, "moist");
    }

    std::string WsWorldgenBiome(double HeightM, double Moisture)
    {
        if (HeightM < -180.0) return "water";
        if (HeightM < -80.0) return "tundra";
        if (HeightM < 40.0)
        {
            if (Moisture < 0.42) return "steppe";
            return Moisture < 0.62 ? "grassland" : "forest";
        }
        return "highland";
    }

    bool WsWorldgenInDisc(int32_t Ix, int32_t Iy)
    {
        const FWsWorldgenConfig Cfg = WsWorldgenDefaultConfig();
        const double Cx = (static_cast<double>(Ix) + 0.5) * Cfg.ChunkM;
        const double Cy = (static_cast<double>(Iy) + 0.5) * Cfg.ChunkM;
        return std::hypot(Cx, Cy) <= Cfg.RadiusM + Cfg.ChunkM * 0.5;
    }

    std::vector<std::pair<int32_t, int32_t>> WsWorldgenAllDiscCoords()
    {
        const FWsWorldgenConfig Cfg = WsWorldgenDefaultConfig();
        const int32_t Lo = -(Cfg.GridN / 2);
        const int32_t Hi = Cfg.GridN / 2;
        std::vector<std::pair<int32_t, int32_t>> Out;
        for (int32_t Iy = Lo; Iy < Hi; ++Iy)
            for (int32_t Ix = Lo; Ix < Hi; ++Ix)
                if (WsWorldgenInDisc(Ix, Iy)) Out.emplace_back(Ix, Iy);
        std::sort(Out.begin(), Out.end(), [](const auto& A, const auto& B)
        {
            return A.second != B.second ? A.second < B.second : A.first < B.first;
        });
        return Out;
    }

    std::string WsWorldgenStableId(const std::string& Prefix, const std::string& Namespace, const FWsJson& KeyObj)
    {
        using namespace WsWorldgenDetail;
        return StableId(Prefix, Namespace, KeyObj);
    }

    namespace WsWorldgenDetail
    {
        FWsJson SettlementHistory(int32_t Seed, const std::string& SettlementId)
        {
            uint64_t H = WsCryptoBlake2bU64("hist\x1f" + std::to_string(Seed) + "\x1f" + SettlementId);
            const char* Kinds[5] = {"founded", "first_harvest", "temple_raised", "plague_years", "treaty_signed"};
            int64_t Year = 1 + static_cast<int64_t>(H % 7);
            FWsJson Events = FWsJson::MakeArray();
            for (int32_t i = 0; i < 5; ++i)
            {
                H = WsCryptoBlake2bU64("hist\x1f" + std::to_string(Seed) + "\x1f" + SettlementId + "\x1f" + std::to_string(i));
                Year += 3 + static_cast<int64_t>(H % 19);
                FWsJson Key = FWsJson::MakeObject();
                Key.Set("seed", FWsJson::MakeInt(Seed));
                Key.Set("settlement", FWsJson::MakeString(SettlementId));
                Key.Set("ordinal", FWsJson::MakeInt(i));
                FWsJson Ev = FWsJson::MakeObject();
                Ev.Set("event_id", FWsJson::MakeString(StableId("wev", "worldsim/worldgen-history/v1", Key)));
                Ev.Set("type", FWsJson::MakeString(Kinds[i]));
                Ev.Set("year", FWsJson::MakeInt(Year));
                Ev.Set("magnitude", FWsJson::MakeDouble(WsPythonRound(static_cast<double>(H % 1000) / 1000.0, 6)));
                Events.Push(std::move(Ev));
            }
            return Events;
        }

        bool CoordLess(const std::pair<int32_t, int32_t>& A, const std::pair<int32_t, int32_t>& B)
        {
            return A.second != B.second ? A.second < B.second : A.first < B.first;
        }
    }

    static FWsResourceField WsResourceSample(int32_t Seed,int32_t Ix,int32_t Iy,const std::string& Salt)
    {
        const auto Key=WsWorldgenDetail::HashU64({std::to_string(Seed),std::to_string(Ix),std::to_string(Iy),"res",Salt});
        const auto Field=[Key](int Shift)
        {
            return WsPythonRound(static_cast<double>((Key >> Shift) & 0xFFFF) / 65535.0,6);
        };
        return {Field(8),Field(24),Field(40),Key};
    }

    FWsResourceField WsResourcesAt(int32_t Seed,int32_t Ix,int32_t Iy)
    {
        return WsResourceSample(Seed,Ix,Iy,"0");
    }

    bool WsSettlementCandidate(int32_t Seed,int32_t Ix,int32_t Iy)
    {
        return WsWorldgenDetail::HashU64({std::to_string(Seed),std::to_string(Ix),std::to_string(Iy),"settle"})%1000<28;
    }

    FWsJson WsSettlementAt(int32_t Seed,int32_t Ix,int32_t Iy,double H,const std::string& Biome,uint64_t ResHash)
    {
        using namespace WsWorldgenDetail;
        if(!(H>-60. && H<150.) || (Biome!="grassland" && Biome!="forest" && Biome!="steppe") ||
            !WsSettlementCandidate(Seed,Ix,Iy)) return FWsJson::MakeNull();
        const double Cx=(double(Ix)+.5)*WsWorldgenDefaultConfig().ChunkM;
        const double Cy=(double(Iy)+.5)*WsWorldgenDefaultConfig().ChunkM;
        const char* Cultures[4] = {"riverfolk", "steppe_clans", "forest_wardens", "highland_holds"};
        FWsJson Key = FWsJson::MakeObject();
        Key.Set("seed", FWsJson::MakeInt(Seed));
        Key.Set("ix", FWsJson::MakeInt(Ix));
        Key.Set("iy", FWsJson::MakeInt(Iy));
        const std::string Sid = StableId("stl", "worldsim/settlement/v1", Key);
        const std::string Culture = Cultures[(ResHash >> 4) % 4];
        FWsJson Stl = FWsJson::MakeObject();
        Stl.Set("id", FWsJson::MakeString(Sid));
        Stl.Set("coord", MakeCoordPair(Ix, Iy));
        Stl.Set("center_m", MakeCenterPair(Cx, Cy));
        Stl.Set("height_m", FWsJson::MakeDouble(WsPythonRound(H, 6)));
        Stl.Set("biome", FWsJson::MakeString(Biome));
        Stl.Set("culture", FWsJson::MakeString(Culture));
        Stl.Set("history", SettlementHistory(Seed, Sid));
        return Stl;
    }

    FWsWorldgenResult WsWorldgenGenerate(int32_t Seed,
        const std::vector<std::pair<int32_t, int32_t>>* ChunkOrder)
    {
        using namespace WsWorldgenDetail;
        FWsWorldgenResult Result;
        const FWsWorldgenConfig Cfg = WsWorldgenDefaultConfig();
        const auto Canonical = WsWorldgenAllDiscCoords();
        std::vector<std::pair<int32_t, int32_t>> Coords;
        if (!ChunkOrder) Coords = Canonical;
        else
        {
            Coords = *ChunkOrder;
            auto Sorted = Coords;
            std::sort(Sorted.begin(), Sorted.end(), CoordLess);
            if (Sorted != Canonical)
            {
                Result.Error = "chunk_order must be a permutation of in-disc chunk coordinates";
                return Result;
            }
        }

        FWsJson Chunks = FWsJson::MakeArray();
        FWsJson Settlements = FWsJson::MakeArray();
        for (const auto& Coord : Coords)
        {
            const int32_t Ix = Coord.first;
            const int32_t Iy = Coord.second;
            const double Cx = (static_cast<double>(Ix) + 0.5) * Cfg.ChunkM;
            const double Cy = (static_cast<double>(Iy) + 0.5) * Cfg.ChunkM;
            const double H = WsWorldgenHeightAtM(Cx, Cy, Seed);
            const double M = WsWorldgenMoistureAtM(Cx, Cy, Seed);
            const std::string Biome = WsWorldgenBiome(H, M);
            std::string Salt = "0";
            if (WsIsFault(EWsFault::WorldgenGlobalRng))
            {
                ++GWsWorldgenFaultOrderCounter;
                Salt = std::to_string(GWsWorldgenFaultOrderCounter);
            }
            const auto Field=WsResourceSample(Seed,Ix,Iy,Salt);
            const uint64_t ResHash=Field.Key;
            FWsJson Resource = FWsJson::MakeObject();
            Resource.Set("fertility", FWsJson::MakeDouble(Field.Fertility));
            Resource.Set("ore", FWsJson::MakeDouble(Field.Ore));
            Resource.Set("wood", FWsJson::MakeDouble(Field.Wood));
            FWsJson Chunk = FWsJson::MakeObject();
            Chunk.Set("coord", MakeCoordPair(Ix, Iy));
            Chunk.Set("center_m", MakeCenterPair(Cx, Cy));
            Chunk.Set("height_m", FWsJson::MakeDouble(WsPythonRound(H, 6)));
            Chunk.Set("moisture", FWsJson::MakeDouble(WsPythonRound(M, 6)));
            Chunk.Set("biome", FWsJson::MakeString(Biome));
            Chunk.Set("resource", Resource);
            Chunks.Push(std::move(Chunk));

            auto Settlement=WsSettlementAt(Seed,Ix,Iy,H,Biome,ResHash);
            if(!Settlement.IsNull()) Settlements.Push(std::move(Settlement));
        }

        // Deterministic canonical sort of output regardless of generation order.
        std::sort(Chunks.ArrayValue.begin(), Chunks.ArrayValue.end(), [](const FWsJson& A, const FWsJson& B)
        {
            const auto& CA = A.Find("coord")->ArrayValue;
            const auto& CB = B.Find("coord")->ArrayValue;
            const int64_t Ay = CA[1].IntValue, Bx = CB[1].IntValue;
            if (Ay != Bx) return Ay < Bx;
            return CA[0].IntValue < CB[0].IntValue;
        });
        std::sort(Settlements.ArrayValue.begin(), Settlements.ArrayValue.end(), [](const FWsJson& A, const FWsJson& B)
        {
            return A.Find("id")->StringValue < B.Find("id")->StringValue;
        });

        FWsJson CfgJson = FWsJson::MakeObject();
        CfgJson.Set("seed", FWsJson::MakeInt(Seed));
        CfgJson.Set("diameter_m", FWsJson::MakeDouble(Cfg.DiameterM));
        CfgJson.Set("chunk_m", FWsJson::MakeDouble(Cfg.ChunkM));
        CfgJson.Set("radius_m", FWsJson::MakeDouble(Cfg.RadiusM));
        CfgJson.Set("grid_n", FWsJson::MakeInt(Cfg.GridN));
        CfgJson.Set("height_octaves", FWsJson::MakeInt(Cfg.HeightOctaves));
        CfgJson.Set("height_amplitude_m", FWsJson::MakeDouble(Cfg.HeightAmplitudeM));
        FWsJson Units = FWsJson::MakeObject();
        Units.Set("distance", FWsJson::MakeString("m"));
        Units.Set("time", FWsJson::MakeString("s"));

        FWsJson State = FWsJson::MakeObject();
        State.Set("schema_version", FWsJson::MakeInt(1));
        State.Set("kind", FWsJson::MakeString("worldgen"));
        State.Set("seed", FWsJson::MakeInt(Seed));
        State.Set("config", CfgJson);
        State.Set("chunks", Chunks);
        State.Set("settlements", Settlements);
        State.Set("units", Units);

        Result.Chunks = static_cast<int32_t>(State.Find("chunks")->ArrayValue.size());
        Result.Settlements = static_cast<int32_t>(State.Find("settlements")->ArrayValue.size());
        int32_t HistoryCount = 0;
        for (const auto& Stl : State.Find("settlements")->ArrayValue)
            HistoryCount += static_cast<int32_t>(Stl.Find("history")->ArrayValue.size());
        Result.HistoryEvents = HistoryCount;
        Result.StateHash = WsCryptoBlake2bHex("state\x1f" + WsCanonicalJsonOrEmpty(State), 16);
        Result.State = std::move(State);
        Result.bOk = true;
        return Result;
    }

    namespace WsWorldgenDetail
    {
        const FWsJson* FindPoint(const FWsWorldgenSampleResult& Sample, double X, double Y)
        {
            for (const auto& P : Sample.Document.Find("points")->ArrayValue)
            {
                if (P.Find("x_m")->DoubleValue == X && P.Find("y_m")->DoubleValue == Y) return &P;
            }
            return nullptr;
        }
    }

    FWsWorldgenSampleResult WsWorldgenSampleHeightPoints(int32_t Seed, double ResolutionM)
    {
        using namespace WsWorldgenDetail;
        FWsWorldgenSampleResult Result;
        if (!(ResolutionM > 0.0) || !std::isfinite(ResolutionM))
        {
            Result.Error = "resolution must be positive";
            return Result;
        }
        const double Half = WsWorldgenDefaultConfig().RadiusM;
        const int64_t N = static_cast<int64_t>(WsPythonRound(2.0 * Half / ResolutionM, 0));
        FWsJson Points = FWsJson::MakeArray();
        FWsJson HashPairs = FWsJson::MakeArray();
        for (int64_t Iy = 0; Iy <= N; ++Iy)
        {
            const double Y = -Half + static_cast<double>(Iy) * ResolutionM;
            for (int64_t Ix = 0; Ix <= N; ++Ix)
            {
                const double X = -Half + static_cast<double>(Ix) * ResolutionM;
                if (std::hypot(X, Y) <= Half)
                {
                    const double H = WsWorldgenHeightAtM(X, Y, Seed);
                    FWsJson P = FWsJson::MakeObject();
                    P.Set("x_m", FWsJson::MakeDouble(WsPythonRound(X, 6)));
                    P.Set("y_m", FWsJson::MakeDouble(WsPythonRound(Y, 6)));
                    P.Set("height_m", FWsJson::MakeDouble(H));
                    Points.Push(std::move(P));
                    FWsJson Triple = FWsJson::MakeArray();
                    Triple.Push(FWsJson::MakeDouble(WsPythonRound(X, 6)));
                    Triple.Push(FWsJson::MakeDouble(WsPythonRound(Y, 6)));
                    Triple.Push(FWsJson::MakeDouble(H));
                    HashPairs.Push(std::move(Triple));
                }
            }
        }
        auto LessPoint = [](const FWsJson& A, const FWsJson& B)
        {
            const double Ax = A.Find("x_m")->DoubleValue, Ay = A.Find("y_m")->DoubleValue;
            const double Bx = B.Find("x_m")->DoubleValue, By = B.Find("y_m")->DoubleValue;
            if (Ax != Bx) return Ax < Bx;
            return Ay < By;
        };
        std::sort(Points.ArrayValue.begin(), Points.ArrayValue.end(), LessPoint);
        std::sort(HashPairs.ArrayValue.begin(), HashPairs.ArrayValue.end(), [](const FWsJson& A, const FWsJson& B)
        {
            const double Ax = A.ArrayValue[0].DoubleValue, Ay = A.ArrayValue[1].DoubleValue;
            const double Bx = B.ArrayValue[0].DoubleValue, By = B.ArrayValue[1].DoubleValue;
            if (Ax != Bx) return Ax < Bx;
            return Ay < By;
        });
        const std::string Hash = WsCryptoBlake2bHex(WsCanonicalJsonOrEmpty(HashPairs), 16);
        FWsJson Doc = FWsJson::MakeObject();
        Doc.Set("seed", FWsJson::MakeInt(Seed));
        Doc.Set("resolution_m", FWsJson::MakeDouble(ResolutionM));
        Doc.Set("points", std::move(Points));
        Doc.Set("hash", FWsJson::MakeString(Hash));
        Result.PointCount = static_cast<int32_t>(Doc.Find("points")->ArrayValue.size());
        Result.Hash = Hash;
        Result.Document = std::move(Doc);
        Result.bOk = true;
        return Result;
    }
}
