#include "WorldSimNative/WorldSimNativeSociety.h"

#include "WorldSimNative/WorldSimNativeCrypto.h"
#include "WorldSimNative/WorldSimNativeEvents.h"
#include "WorldSimNative/WorldSimNativeFaults.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <vector>

namespace WorldSimNative
{
    namespace WsSocietyDetail
    {
        const uint64_t GWsMask64 = 0xFFFFFFFFFFFFFFFFull;
        const double GWsStarvationDeathCoeff = 0.10;
        const double GWsFuelDeathCoeff = 0.04;
        const char* const GWsSocialKeys[6] = {"legitimacy", "cohesion", "fear", "zeal", "unrest", "admin_capacity"};

        double Clamp(double V, double Lo, double Hi) { return V < Lo ? Lo : (V > Hi ? Hi : V); }

        struct FArchetype
        {
            double LandHa = 0, YieldKgHaDay = 0, NeedGrainKgPersonDay = 0;
            double FuelNeedJPersonDay = 0, FuelYieldJHaDay = 0;
            double BirthRateDay = 0, DeathBaseDay = 0, SpoilageRate = 0, ShockSigma = 0;
            double Rho = 0, LaborRefPersons = 0, GrainReserveDays = 0, FuelReserveDays = 0;
            double InitialPop = 0, InitGrainLo = 0, InitGrainHi = 0, InitFuelLo = 0, InitFuelHi = 0;
            double ShockHazardPerDay = 0, ShockDurLo = 0, ShockDurHi = 0, ShockSevLo = 0, ShockSevHi = 0;
            double LegitBias = 0, FearBias = 0, ZealBias = 0;
        };

        const FArchetype GWsLife = {
            500.0, 18.0, 0.60, 2.5e6, 8.0e7, 0.00038, 0.00010, 0.0004, 0.050,
            0.75, 5000.0, 6.0, 5.0, 12000.0, 9000.0, 19000.0, 2.0, 4.5,
            0.0018, 240.0, 960.0, 0.20, 0.80, 0.12, -0.03, 0.06
        };
        const FArchetype GWsDeath = {
            500.0, 18.2, 0.62, 3.2e6, 8.2e7, 0.00065, 0.00013, 0.0007, 0.080,
            0.74, 5000.0, 5.0, 4.0, 12000.0, 6000.0, 14000.0, 1.5, 3.5,
            0.0018, 240.0, 960.0, 0.20, 0.80, 0.02, 0.14, 0.04
        };

        const FArchetype& ArchetypeFor(const std::string& Arch) { return Arch == "death" ? GWsDeath : GWsLife; }

        struct FSplitMix64
        {
            uint64_t State = 0;
            explicit FSplitMix64(const std::string& Seed) : State(WsCryptoBlake2bU64("soc\x1f" + Seed)) {}
            uint64_t NextU64()
            {
                State = (State + 0x9E3779B97F4A7C15ull) & GWsMask64;
                uint64_t Z = State;
                Z = ((Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ull) & GWsMask64;
                Z = ((Z ^ (Z >> 27)) * 0x94D049BB133111EBull) & GWsMask64;
                return (Z ^ (Z >> 31)) & GWsMask64;
            }
            double Uniform() { return static_cast<double>(NextU64() >> 11) / static_cast<double>(1ull << 53); }
            double ApproxNormal() { return (Uniform() + Uniform() + Uniform() - 1.5) * 2.0; }
        };

        struct FLedger
        {
            double InitialGrainKg = 0, HarvestGrainKg = 0, TransferInGrainKg = 0, TransferOutGrainKg = 0;
            double SpoilageGrainKg = 0, ConsumedGrainKg = 0;
            double InitialFuelJ = 0, HarvestFuelJ = 0, SpoilageFuelJ = 0, ConsumedFuelJ = 0;
            double InitialPop = 0, BirthsPersons = 0, DeathsPersons = 0;
        };
        struct FEstimates
        {
            double Legitimacy = 0, Cohesion = 0, Fear = 0, Zeal = 0, Unrest = 0, AdminCapacity = 0;
            double& Get(const std::string& Key)
            {
                if (Key == "legitimacy") return Legitimacy;
                if (Key == "cohesion") return Cohesion;
                if (Key == "fear") return Fear;
                if (Key == "zeal") return Zeal;
                if (Key == "unrest") return Unrest;
                return AdminCapacity;
            }
            double Get(const std::string& Key) const
            {
                return const_cast<FEstimates*>(this)->Get(Key);
            }
        };
        struct FProvince
        {
            std::string Id, ArchetypeName;
            int32_t Idx = 0;
            double Population = 0, GrainKg = 0, FuelJ = 0, LandHa = 0, Weather = 1.0;
            FSplitMix64 Rng{""};
            double LastNutrition = 1.0, LastFuelRatio = 1.0, LastBirths = 0.0, LastDeaths = 0.0;
            bool bReceivedTransfer = false;
            FLedger L;
            FEstimates Est;
            FProvince() : Rng("life\x1f0\x1fweather\x1f0") {}
        };

        struct FTransferStats { int64_t Count = 0; double TotalKg = 0.0; uint64_t Hash = 1469598103934665603ull; };

        // Python format(amount, ".12g") compatible for positive finite values.
        std::string FormatG12(double Value)
        {
            if (Value == 0.0) return "0";
            char Buffer[64];
            const auto Res = std::to_chars(Buffer, Buffer + sizeof(Buffer), Value, std::chars_format::general, 12);
            std::string S = Res.ec == std::errc() ? std::string(Buffer, Res.ptr) : std::string("0");
            // Normalize exponent to Python's at-least-two-digit form without plus padding differences.
            const size_t EPos = S.find_first_of("eE");
            if (EPos != std::string::npos)
            {
                std::string Mant = S.substr(0, EPos);
                std::string Exp = S.substr(EPos + 1);
                char Sign = '+';
                size_t I = 0;
                if (!Exp.empty() && (Exp[0] == '+' || Exp[0] == '-')) { Sign = Exp[0]; I = 1; }
                while (I + 1 < Exp.size() && Exp[I] == '0') ++I;
                S = Mant + "e" + Sign + Exp.substr(I);
            }
            return S;
        }

        FProvince NewProvince(const std::string& Arch, int32_t Seed, int32_t PIdx)
        {
            const FArchetype& P = ArchetypeFor(Arch);
            FSplitMix64 InitRng(std::to_string(Seed) + "\x1f" + Arch + "\x1finit\x1f" + std::to_string(PIdx));
            const double Pop = P.InitialPop * (0.95 + 0.10 * InitRng.Uniform());
            const double Grain = P.InitGrainLo + (P.InitGrainHi - P.InitGrainLo) * InitRng.Uniform();
            const double Fuel = Pop * P.FuelNeedJPersonDay
                * (P.InitFuelLo + (P.InitFuelHi - P.InitFuelLo) * InitRng.Uniform());
            FProvince Pr;
            Pr.Id = Arch + "_p" + std::to_string(PIdx);
            Pr.ArchetypeName = Arch;
            Pr.Idx = PIdx;
            Pr.Population = Pop;
            Pr.GrainKg = Grain;
            Pr.FuelJ = Fuel;
            Pr.LandHa = P.LandHa;
            Pr.Weather = 1.0;
            Pr.Rng = FSplitMix64(std::to_string(Seed) + "\x1f" + Arch + "\x1fweather\x1f" + std::to_string(PIdx));
            Pr.L.InitialGrainKg = Grain;
            Pr.L.InitialFuelJ = Fuel;
            Pr.L.InitialPop = Pop;
            if (Arch == "life")
            {
                Pr.Est = {0.62, 0.62, 0.25, 0.52, 0.30, 0.60};
            }
            else
            {
                Pr.Est = {0.55, 0.58, 0.38, 0.50, 0.34, 0.64};
            }
            return Pr;
        }

        double UpdateWeather(FProvince& Pr, const FArchetype& P)
        {
            const double Z = Pr.Rng.ApproxNormal();
            double W = 1.0 + P.Rho * (Pr.Weather - 1.0) + P.ShockSigma * Z;
            W = Clamp(W, 0.55, 1.30);
            Pr.Weather = W;
            return W;
        }

        void TransferPolicy(std::vector<FProvince>& Provinces, const std::string& Arch, int32_t Day,
            std::vector<FWsSocietyTransfer>& Transfers, FTransferStats& Stats)
        {
            const FArchetype& P = ArchetypeFor(Arch);
            const double Need = P.NeedGrainKgPersonDay;
            const double ReserveDays = P.GrainReserveDays;
            std::vector<int32_t> Order(Provinces.size());
            for (size_t i = 0; i < Provinces.size(); ++i) Order[i] = static_cast<int32_t>(i);
            std::stable_sort(Order.begin(), Order.end(), [&Provinces, Need](int32_t A, int32_t B)
            {
                const double KA = Provinces[A].GrainKg / std::max(1.0, Provinces[A].Population * Need);
                const double KB = Provinces[B].GrainKg / std::max(1.0, Provinces[B].Population * Need);
                return KA < KB;
            });
            for (int32_t RecIdx : Order)
            {
                FProvince& Rec = Provinces[RecIdx];
                const double Reserve = Rec.Population * Need * ReserveDays;
                if (Rec.GrainKg >= Reserve) continue;
                const FEstimates& Est = Rec.Est;
                if (!(Est.Unrest >= 0.40 || Est.Legitimacy <= 0.50)) continue;
                const double Deficit = Reserve - Rec.GrainKg;
                int32_t DonorIdx = -1;
                double BestKey = 0.0;
                for (size_t i = 0; i < Provinces.size(); ++i)
                {
                    if (static_cast<int32_t>(i) == RecIdx) continue;
                    const FProvince& D = Provinces[i];
                    const double Key = D.GrainKg - D.Population * Need * ReserveDays;
                    if (DonorIdx < 0 || Key > BestKey || (Key == BestKey && D.Idx < Provinces[DonorIdx].Idx))
                    {
                        DonorIdx = static_cast<int32_t>(i);
                        BestKey = Key;
                    }
                }
                if (DonorIdx < 0) continue;
                FProvince& Donor = Provinces[DonorIdx];
                const double DonorReserve = Donor.Population * Need * ReserveDays;
                const double Available = std::max(0.0, Donor.GrainKg - DonorReserve);
                const double Amount = std::min({Deficit, Available, 3000.0});
                if (Amount > 1e-6)
                {
                    if (WsIsFault(EWsFault::SocietyInjectGrain))
                    {
                        Rec.GrainKg += Amount;
                        Rec.L.TransferInGrainKg += Amount;
                    }
                    else
                    {
                        Donor.GrainKg -= Amount;
                        Donor.L.TransferOutGrainKg += Amount;
                        Rec.GrainKg += Amount;
                        Rec.L.TransferInGrainKg += Amount;
                    }
                    Rec.bReceivedTransfer = true;
                    FWsSocietyTransfer Tr;
                    Tr.Day = Day; Tr.From = Donor.Id; Tr.To = Rec.Id; Tr.AmountKg = Amount;
                    Transfers.push_back(Tr);
                    ++Stats.Count;
                    Stats.TotalKg += Amount;
                    const std::string Key = "tr\x1f" + std::to_string(Day) + "\x1f" + Donor.Id + "\x1f"
                        + Rec.Id + "\x1f" + FormatG12(Amount);
                    const uint64_t H = WsCryptoBlake2bU64(Key);
                    Stats.Hash = (Stats.Hash * 1000003ull ^ H) & GWsMask64;
                }
            }
        }

        void UpdateSocial(FProvince& Pr, const FArchetype& P, const std::string& Arch, double WeightScale)
        {
            FEstimates& Est = Pr.Est;
            const double Nutrition = Pr.LastNutrition;
            const double FuelRatio = Pr.LastFuelRatio;
            const double Pop = std::max(1.0, Pr.Population);
            const double Need = P.NeedGrainKgPersonDay;
            const double GrainMonths = Pr.GrainKg / std::max(1.0, Pop * Need * 30.0);
            const double DeathPressure = (Pr.LastDeaths / Pop) * 100.0;
            const double Received = Pr.bReceivedTransfer ? 0.05 : 0.0;
            const double Obs = WeightScale;
            double LegitTarget, FearTarget, ZealTarget, CohesionTarget, AdminTarget;
            if (Arch == "life")
            {
                LegitTarget = 0.52 + P.LegitBias
                    + Obs * (0.35 * (Nutrition - 0.7) + 0.15 * (FuelRatio - 0.7)
                        + 0.10 * std::tanh((GrainMonths - 1.0) * 2.0) + Received);
                FearTarget = 0.15 + P.FearBias
                    + Obs * (0.20 * (1.0 - FuelRatio) + 0.15 * (1.0 - Nutrition)
                        + 0.02 * std::max(0.0, DeathPressure));
                ZealTarget = 0.45 + P.ZealBias + Obs * (0.15 * (Nutrition - 0.6) + Received);
                CohesionTarget = 0.50 + Obs * (0.25 * Nutrition + 0.15 * FuelRatio
                    + Received - 0.15 * Est.Unrest);
                AdminTarget = Clamp(0.95 * Est.AdminCapacity
                    + 0.05 * (1.0 - std::max(0.0, Pop / 60000.0 - 0.7)), 0.0, 1.0);
            }
            else
            {
                LegitTarget = 0.40 + P.LegitBias
                    + Obs * (0.25 * (FuelRatio - 0.7) + 0.15 * (Nutrition - 0.7)
                        + 0.18 * Est.Fear - 0.10 * Est.Unrest
                        + 0.05 * Received + 0.04 * (Nutrition < 0.85 ? 1.0 : 0.0));
                FearTarget = 0.28 + P.FearBias
                    + Obs * (0.20 * (1.0 - FuelRatio) + 0.15 * (1.0 - Nutrition)
                        + 0.02 * std::max(0.0, DeathPressure));
                ZealTarget = 0.46 + P.ZealBias + Obs * (0.12 * (Nutrition - 0.6) + 0.08 * Est.Fear);
                CohesionTarget = 0.48 + Obs * (0.20 * Nutrition + 0.15 * FuelRatio
                    + 0.10 * Est.Fear + Received - 0.12 * Est.Unrest);
                AdminTarget = Clamp(0.95 * Est.AdminCapacity
                    + 0.05 * (1.0 - std::max(0.0, Pop / 60000.0 - 0.7)), 0.0, 1.0);
            }
            Est.Legitimacy = Clamp(0.90 * Est.Legitimacy + 0.10 * LegitTarget, 0.0, 1.0);
            Est.Fear = Clamp(0.90 * Est.Fear + 0.10 * FearTarget, 0.0, 1.0);
            Est.Zeal = Clamp(0.92 * Est.Zeal + 0.08 * ZealTarget, 0.0, 1.0);
            Est.Cohesion = Clamp(0.88 * Est.Cohesion + 0.12 * CohesionTarget, 0.0, 1.0);
            Est.AdminCapacity = AdminTarget;
            const double UnrestTarget = 1.0 - 0.55 * Est.Legitimacy - 0.35 * Nutrition + 0.25 * Est.Fear
                + 0.10 * (1.0 - Est.Cohesion);
            Est.Unrest = Clamp(0.85 * Est.Unrest + 0.15 * UnrestTarget, 0.0, 1.0);
        }

        FWsJson ProvinceFinalJson(const std::vector<FProvince>& Provinces)
        {
            FWsJson Arr = FWsJson::MakeArray();
            for (const auto& Pr : Provinces)
            {
                FWsJson Row = FWsJson::MakeArray();
                Row.Push(FWsJson::MakeString(Pr.Id));
                Row.Push(FWsJson::MakeDouble(Pr.Population));
                Row.Push(FWsJson::MakeDouble(Pr.GrainKg));
                Row.Push(FWsJson::MakeDouble(Pr.FuelJ));
                Row.Push(FWsJson::MakeDouble(Pr.LandHa));
                Arr.Push(std::move(Row));
            }
            return Arr;
        }

        FWsJson EstimatesMeanJson(const std::vector<FProvince>& Provinces)
        {
            FWsJson Mean = FWsJson::MakeObject();
            for (const char* Key : GWsSocialKeys)
            {
                double Sum = 0.0;
                for (const auto& Pr : Provinces) Sum += Pr.Est.Get(Key);
                Mean.Set(Key, FWsJson::MakeDouble(Sum / static_cast<double>(Provinces.size())));
            }
            return Mean;
        }
    }

    FWsEmpireResult WsSocietyRunEmpire(const std::string& Archetype, int32_t Seed,
        int32_t HorizonDays, bool bPolicyFeedback, double SocialWeightScale, double PopScale)
    {
        using namespace WsSocietyDetail;
        const FArchetype& P = ArchetypeFor(Archetype);
        std::vector<FProvince> Provinces;
        for (int32_t i = 0; i < WsSocietyProvincesPerEmpire; ++i) Provinces.push_back(NewProvince(Archetype, Seed, i));
        if (PopScale != 1.0)
        {
            for (auto& Pr : Provinces)
            {
                Pr.Population *= PopScale;
                Pr.LandHa *= PopScale;
                Pr.GrainKg *= PopScale;
                Pr.FuelJ *= PopScale;
                Pr.L.InitialGrainKg *= PopScale;
                Pr.L.InitialFuelJ *= PopScale;
                Pr.L.InitialPop *= PopScale;
            }
        }
        std::vector<FWsSocietyTransfer> Transfers;
        FTransferStats Stats;
        FSplitMix64 ShockRng(std::to_string(Seed) + "\x1f" + Archetype + "\x1fempire_shock");
        int64_t ShockLeft = 0;
        double ShockSev = 0.0;
        int64_t ShocksStarted = 0;
        int64_t ShockDaysTotal = 0;
        int64_t OpCount = 0;
        for (int32_t Day = 0; Day < HorizonDays; ++Day)
        {
            if (ShockLeft <= 0)
            {
                if (ShockRng.Uniform() < P.ShockHazardPerDay)
                {
                    ShockLeft = static_cast<int64_t>(P.ShockDurLo + ShockRng.Uniform() * (P.ShockDurHi - P.ShockDurLo));
                    const double U = ShockRng.Uniform();
                    ShockSev = P.ShockSevLo + (P.ShockSevHi - P.ShockSevLo) * (U * U);
                    ++ShocksStarted;
                }
                else
                {
                    ShockSev = 0.0;
                }
            }
            if (ShockSev > 0.0)
            {
                ++ShockDaysTotal;
                --ShockLeft;
            }
            for (auto& Pr : Provinces)
            {
                ++OpCount;
                const double W = UpdateWeather(Pr, P);
                double GrainShock, FuelShock, FuelNeedMult;
                if (Archetype == "life")
                {
                    GrainShock = 1.0 - ShockSev;
                    FuelShock = 1.0 - 0.5 * ShockSev;
                    FuelNeedMult = 1.0;
                }
                else
                {
                    GrainShock = 1.0 - 0.5 * ShockSev;
                    FuelShock = 1.0 - ShockSev;
                    FuelNeedMult = 1.0 + 0.5 * ShockSev;
                }
                const double LaborFactor = Clamp(Pr.Population / P.LaborRefPersons, 0.35, 1.0);
                const double HarvestGrain = Pr.LandHa * P.YieldKgHaDay * W * LaborFactor * GrainShock;
                const double HarvestFuel = Pr.LandHa * P.FuelYieldJHaDay * W * LaborFactor * FuelShock;
                Pr.GrainKg += HarvestGrain;
                Pr.FuelJ += HarvestFuel;
                Pr.L.HarvestGrainKg += HarvestGrain;
                Pr.L.HarvestFuelJ += HarvestFuel;
                const double SpoilG = Pr.GrainKg * P.SpoilageRate;
                const double SpoilF = Pr.FuelJ * 0.0002;
                Pr.GrainKg -= SpoilG;
                Pr.FuelJ -= SpoilF;
                Pr.L.SpoilageGrainKg += SpoilG;
                Pr.L.SpoilageFuelJ += SpoilF;
                Pr.bReceivedTransfer = false;
            }
            if (bPolicyFeedback) TransferPolicy(Provinces, Archetype, Day, Transfers, Stats);
            for (auto& Pr : Provinces)
            {
                const double NeedGrain = Pr.Population * P.NeedGrainKgPersonDay;
                const double TakeGrain = NeedGrain > 0.0 ? std::min(NeedGrain, Pr.GrainKg) : 0.0;
                Pr.GrainKg -= TakeGrain;
                Pr.L.ConsumedGrainKg += TakeGrain;
                const double Nutrition = NeedGrain > 0.0 ? (TakeGrain / NeedGrain) : 1.0;
                const double NeedFuel = Pr.Population * P.FuelNeedJPersonDay
                    * ((Archetype == "death") ? FuelNeedMult : 1.0);
                const double TakeFuel = NeedFuel > 0.0 ? std::min(NeedFuel, Pr.FuelJ) : 0.0;
                Pr.FuelJ -= TakeFuel;
                Pr.L.ConsumedFuelJ += TakeFuel;
                const double FuelRatio = NeedFuel > 0.0 ? (TakeFuel / NeedFuel) : 1.0;
                Pr.LastNutrition = Nutrition;
                Pr.LastFuelRatio = FuelRatio;
                const double Pop = Pr.Population;
                const double BirthFactor = Clamp((0.7 * Nutrition + 0.3 * FuelRatio - 0.35) / 0.65, 0.0, 1.5);
                const double Births = Pop * P.BirthRateDay * BirthFactor;
                const double DeathRate = P.DeathBaseDay + GWsStarvationDeathCoeff * std::max(0.0, 1.0 - Nutrition)
                    + GWsFuelDeathCoeff * std::max(0.0, 1.0 - FuelRatio);
                const double Deaths = std::min(Pop, Pop * DeathRate);
                Pr.Population = std::max(0.0, Pop + Births - Deaths);
                Pr.L.BirthsPersons += Births;
                Pr.L.DeathsPersons += Deaths;
                Pr.LastBirths = Births;
                Pr.LastDeaths = Deaths;
                UpdateSocial(Pr, P, Archetype, SocialWeightScale);
            }
        }
        double Worst = 0.0;
        double MinStock = 0.0;
        for (const auto& Pr : Provinces)
        {
            const FLedger& L = Pr.L;
            const double GPred = L.InitialGrainKg + L.HarvestGrainKg + L.TransferInGrainKg
                - L.TransferOutGrainKg - L.SpoilageGrainKg - L.ConsumedGrainKg;
            const double GScale = std::max(1.0, std::fabs(L.InitialGrainKg) + L.HarvestGrainKg + L.ConsumedGrainKg);
            const double FPred = L.InitialFuelJ + L.HarvestFuelJ - L.SpoilageFuelJ - L.ConsumedFuelJ;
            const double FScale = std::max(1.0, std::fabs(L.InitialFuelJ) + L.HarvestFuelJ + L.ConsumedFuelJ);
            const double PPred = L.InitialPop + L.BirthsPersons - L.DeathsPersons;
            const double PScale = std::max(1.0, L.InitialPop + L.BirthsPersons);
            Worst = std::max({Worst, std::fabs(GPred - Pr.GrainKg) / GScale,
                std::fabs(FPred - Pr.FuelJ) / FScale, std::fabs(PPred - Pr.Population) / PScale});
            MinStock = std::min({MinStock, Pr.GrainKg, Pr.FuelJ, Pr.Population});
        }
        double GInitial = 0, GHarvest = 0, GSpoil = 0, GCons = 0, GActual = 0;
        double FInitial = 0, FHarvest = 0, FSpoil = 0, FCons = 0, FActual = 0;
        for (const auto& Pr : Provinces)
        {
            GInitial += Pr.L.InitialGrainKg; GHarvest += Pr.L.HarvestGrainKg;
            GSpoil += Pr.L.SpoilageGrainKg; GCons += Pr.L.ConsumedGrainKg; GActual += Pr.GrainKg;
            FInitial += Pr.L.InitialFuelJ; FHarvest += Pr.L.HarvestFuelJ;
            FSpoil += Pr.L.SpoilageFuelJ; FCons += Pr.L.ConsumedFuelJ; FActual += Pr.FuelJ;
        }
        const double EmpireGrainResidual = std::fabs(GInitial + GHarvest - GSpoil - GCons - GActual)
            / std::max(1.0, GInitial + GHarvest + GCons);
        const double EmpireFuelResidual = std::fabs(FInitial + FHarvest - FSpoil - FCons - FActual)
            / std::max(1.0, FInitial + FHarvest + FCons);
        Worst = std::max({Worst, EmpireGrainResidual, EmpireFuelResidual});
        double EstMin = 1e300, EstMax = -1e300;
        for (const auto& Pr : Provinces)
        {
            for (const char* Key : GWsSocialKeys)
            {
                const double V = Pr.Est.Get(Key);
                EstMin = std::min(EstMin, V); EstMax = std::max(EstMax, V);
            }
        }
        double InitialPop = 0, FinalPop = 0, FinalGrain = 0, FinalFuel = 0;
        for (const auto& Pr : Provinces)
        {
            InitialPop += Pr.L.InitialPop; FinalPop += Pr.Population;
            FinalGrain += Pr.GrainKg; FinalFuel += Pr.FuelJ;
        }
        const double Ratio = InitialPop > 0.0 ? FinalPop / InitialPop : 0.0;
        const std::string Outcome = Ratio < 0.5 ? "collapse" : (Ratio > 1.05 ? "thrive" : "survive_stagnant");

        FWsJson Physical = FWsJson::MakeObject();
        Physical.Set("initial_population", FWsJson::MakeDouble(InitialPop));
        Physical.Set("final_population", FWsJson::MakeDouble(FinalPop));
        Physical.Set("final_grain_kg", FWsJson::MakeDouble(FinalGrain));
        Physical.Set("final_fuel_j", FWsJson::MakeDouble(FinalFuel));
        Physical.Set("population_ratio", FWsJson::MakeDouble(Ratio));
        Physical.Set("outcome", FWsJson::MakeString(Outcome));
        Physical.Set("ledger_residual_rel", FWsJson::MakeDouble(Worst));
        Physical.Set("empire_grain_residual_rel", FWsJson::MakeDouble(EmpireGrainResidual));
        Physical.Set("empire_fuel_residual_rel", FWsJson::MakeDouble(EmpireFuelResidual));
        Physical.Set("min_stock", FWsJson::MakeDouble(MinStock));
        Physical.Set("op_count", FWsJson::MakeInt(OpCount));
        Physical.Set("transfer_count", FWsJson::MakeInt(Stats.Count));
        Physical.Set("transfer_total_kg", FWsJson::MakeDouble(Stats.TotalKg));
        Physical.Set("transfer_hash", FWsJson::MakeUInt(Stats.Hash));
        Physical.Set("shocks_started", FWsJson::MakeInt(ShocksStarted));
        Physical.Set("shock_days", FWsJson::MakeInt(ShockDaysTotal));
        Physical.Set("province_final", ProvinceFinalJson(Provinces));
        const std::string PhysicalHash = WsStateHash(Physical);
        Physical.Set("physical_hash", FWsJson::MakeString(PhysicalHash));

        FWsJson Social = FWsJson::MakeObject();
        Social.Set("kind", FWsJson::MakeString("ESTIMATE"));
        Social.Set("mean", EstimatesMeanJson(Provinces));
        Social.Set("min", FWsJson::MakeDouble(EstMin));
        Social.Set("max", FWsJson::MakeDouble(EstMax));
        Social.Set("uncertainty_note", FWsJson::MakeString(
            "aggregated estimate; ensemble spread reported separately in run_ensemble"));

        FWsEmpireResult R;
        R.Archetype = Archetype;
        R.Seed = Seed;
        R.HorizonDays = HorizonDays;
        R.Physical = std::move(Physical);
        R.SocialEstimates = std::move(Social);
        R.Transfers = std::move(Transfers);
        R.Outcome = Outcome;
        R.LedgerResidualRel = Worst;
        R.MinStock = MinStock;
        R.FinalPopulation = FinalPop;
        R.FinalGrainKg = FinalGrain;
        R.FinalFuelJ = FinalFuel;
        R.PopulationRatio = Ratio;
        R.OpCount = OpCount;
        R.TransferCount = Stats.Count;
        R.TransferTotalKg = Stats.TotalKg;
        R.TransferHash = Stats.Hash;
        return R;
    }

    std::vector<int32_t> WsSocietyEnsembleSeeds()
    {
        std::vector<int32_t> Seeds;
        for (int32_t S = 1000; S < 1032; ++S) Seeds.push_back(S);
        return Seeds;
    }

    FWsJson WsSocietyRunEnsemble(const std::vector<int32_t>& InSeeds, int32_t HorizonDays)
    {
        using namespace WsSocietyDetail;
        const std::vector<int32_t> Seeds = InSeeds.empty() ? WsSocietyEnsembleSeeds() : InSeeds;
        FWsJson Empires = FWsJson::MakeObject();
        for (const std::string Arch : {std::string("life"), std::string("death")})
        {
            int64_t OutcomesCollapse = 0, OutcomesThrive = 0, OutcomesStagnant = 0;
            double WorstLedger = 0.0, MinStock = 0.0;
            std::vector<double> FinalPops, FinalGrain, FinalFuel;
            std::map<std::string, std::vector<double>> EstSeries;
            for (int32_t Seed : Seeds)
            {
                const FWsEmpireResult R = WsSocietyRunEmpire(Arch, Seed, HorizonDays);
                if (R.Outcome == "collapse") ++OutcomesCollapse;
                else if (R.Outcome == "thrive") ++OutcomesThrive;
                else ++OutcomesStagnant;
                WorstLedger = std::max(WorstLedger, R.LedgerResidualRel);
                MinStock = std::min(MinStock, R.MinStock);
                FinalPops.push_back(R.FinalPopulation);
                FinalGrain.push_back(R.FinalGrainKg);
                FinalFuel.push_back(R.FinalFuelJ);
                const FWsJson* Mean = R.SocialEstimates.Find("mean");
                for (const char* Key : GWsSocialKeys)
                    EstSeries[Key].push_back(Mean->Find(Key)->AsDouble());
            }
            const double N = static_cast<double>(Seeds.size());
            FWsJson MeanEst = FWsJson::MakeObject();
            FWsJson StdEst = FWsJson::MakeObject();
            for (const char* Key : GWsSocialKeys)
            {
                const auto& Vals = EstSeries[Key];
                double Mu = 0.0;
                for (double V : Vals) Mu += V;
                Mu /= N;
                double Var = 0.0;
                for (double V : Vals) Var += (V - Mu) * (V - Mu);
                Var /= N;
                MeanEst.Set(Key, FWsJson::MakeDouble(Mu));
                StdEst.Set(Key, FWsJson::MakeDouble(std::sqrt(Var)));
            }
            auto MinOf = [](const std::vector<double>& V) { return *std::min_element(V.begin(), V.end()); };
            auto MaxOf = [](const std::vector<double>& V) { return *std::max_element(V.begin(), V.end()); };
            FWsJson Outcomes = FWsJson::MakeObject();
            Outcomes.Set("collapse", FWsJson::MakeInt(OutcomesCollapse));
            Outcomes.Set("thrive", FWsJson::MakeInt(OutcomesThrive));
            Outcomes.Set("survive_stagnant", FWsJson::MakeInt(OutcomesStagnant));
            FWsJson Truth = FWsJson::MakeObject();
            Truth.Set("final_population_min", FWsJson::MakeDouble(MinOf(FinalPops)));
            Truth.Set("final_population_max", FWsJson::MakeDouble(MaxOf(FinalPops)));
            Truth.Set("final_grain_kg_min", FWsJson::MakeDouble(MinOf(FinalGrain)));
            Truth.Set("final_grain_kg_max", FWsJson::MakeDouble(MaxOf(FinalGrain)));
            Truth.Set("final_fuel_j_min", FWsJson::MakeDouble(MinOf(FinalFuel)));
            Truth.Set("final_fuel_j_max", FWsJson::MakeDouble(MaxOf(FinalFuel)));
            Truth.Set("worst_ledger_residual_rel", FWsJson::MakeDouble(WorstLedger));
            Truth.Set("min_stock", FWsJson::MakeDouble(MinStock));
            FWsJson Social = FWsJson::MakeObject();
            Social.Set("kind", FWsJson::MakeString("ESTIMATE"));
            Social.Set("mean_across_seeds", MeanEst);
            Social.Set("std_across_seeds", StdEst);
            FWsJson Emp = FWsJson::MakeObject();
            Emp.Set("outcomes", Outcomes);
            Emp.Set("seeds", FWsJson::MakeInt(static_cast<int64_t>(Seeds.size())));
            Emp.Set("physical_truth", Truth);
            Emp.Set("social_estimates", Social);
            Empires.Set(Arch, Emp);
        }
        FWsJson SeedsJson = FWsJson::MakeArray();
        for (int32_t S : Seeds) SeedsJson.Push(FWsJson::MakeInt(S));
        FWsJson Doc = FWsJson::MakeObject();
        Doc.Set("seeds", SeedsJson);
        Doc.Set("horizon_days", FWsJson::MakeInt(HorizonDays));
        Doc.Set("empires", Empires);
        return Doc;
    }

    FWsCostProbeResult WsSocietyCostProbe(double Population, int32_t Days, int32_t Seed)
    {
        using namespace WsSocietyDetail;
        FWsCostProbeResult R;
        R.Population = Population;
        R.Days = Days;
        const double Scale = Population / GWsLife.InitialPop;
        const FWsEmpireResult E = WsSocietyRunEmpire("life", Seed, Days, true, 1.0, Scale);
        R.OpCount = E.OpCount;
        R.LedgerResidualRel = E.LedgerResidualRel;
        R.FinalPopulation = E.FinalPopulation;
        return R;
    }
}
