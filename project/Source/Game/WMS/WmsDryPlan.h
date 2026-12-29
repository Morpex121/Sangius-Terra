#pragma once
#include "CoreMinimal.h"
#include "WMS/wms_json.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace WmsDry
{
    // One TT5 root per WMS 1.1 provider. All other features are outside this gate.
    struct FPlan
    {
        const char* World;
        const char* Recipe;
        const char* FileHash;
        const char* Feature;
        int32 Xmm, Ymm, SideMm;
        double HeatK;
    };
    inline constexpr FPlan Plans[] = {
        {"metal_lab_world","metal_lab","3b065952127ad36d35b9eabaa5db0b9e72f6f3c0edd6a17e53627387a8194f08",
         "wgs:wgs.metal_lab:lab_metal:objects:resource_object:copper_samples:811128193472",7380,3461,400,5.},
        {"mixed_lab_world","mixed_lab","0140e94884fa862dd29e95f96f0ce067780d49e3074bf063ea65424fb2efb99b",
         "wgs:wgs.mixed_lab:mixed_lab:objects:resource_object:ore_nodes:25973dc30ad5",15407,2518,450,10.}
    };
    inline const FPlan& PlayPlan()
    {
        const auto* Args=FCommandLine::Get();
        return Plans[FParse::Param(Args,TEXT("TerraWorldSave")) && FParse::Param(Args,TEXT("TerraMixedLab")) ? 1 : 0];
    }
    inline const FPlan* Find(const std::string& World)
    {
        for (const auto& P:Plans) if (P.World==World) return &P;
        return nullptr;
    }
    inline std::string Binding(const FPlan& P)
    {
        return wms::Sha256Hex(std::string("TT5-fit-v1|")+P.FileHash+"|"+P.Feature+
            "|b0bb06071b6e7ff061dcc87afecde5ac24444834496f9f8371edb23cc1bfe170");
    }
    inline wms::JValue Generator(const FPlan& P)
    {
        auto G=wms::JValue::MakeObject();
        G.Set("applicability",wms::JValue::MakeString("APPLICABLE"));
        G.Set("generator_id",wms::JValue::MakeString(P.Recipe));
        G.Set("generator_version",wms::JValue::MakeString("wgs-ref-1.0.0.TT5-fit-v1"));
        G.Set("seed",wms::JValue::MakeInt(1337));
        G.Set("data_version",wms::JValue::MakeString(Binding(P)));
        return G;
    }
    inline bool Matches(const std::string& W,const wms::JValue& Doc)
    {
        auto* P=Find(W);
        if (!P) return true;
        auto* G=Doc.Find("generator");
        return G && wms::CanonicalJson(*G)==wms::CanonicalJson(Generator(*P));
    }
    // Called on the storage worker. No unpinned plan is ever dereferenced.
    struct FResource
    {
        FString Id,Material;
        double Xcm=0.,Ycm=0.,SideCm=0.;
    };
    struct FLabLandform
    {
        FVector2D Center=FVector2D::ZeroVector, Size=FVector2D::ZeroVector;
        FName Material;
        double RiseCm=0.;
        bool Disc=false;
    };
    struct FLabRoute
    {
        FVector2D StationCm=FVector2D::ZeroVector;
        FVector2D PoolCm=FVector2D::ZeroVector;
        double PoolRadiusCm=0.,DepthCm=0.,PoolK=0.;
        double RadiusCm=0.,LimitK=0.,WidthCm=0.;
        TArray<FVector2D> Waypoints;
        TArray<FLabLandform> Landforms;
        bool Reserved(FVector2D P,double Margin) const
        {
            if((P-StationCm).Size()<=Margin+RadiusCm ||
                (PoolRadiusCm>0. && (P-PoolCm).Size()<=Margin+PoolRadiusCm)) return true;
            for(const auto& Land:Landforms)
            {
                const auto D=P-Land.Center;
                if(FMath::Abs(D.X)<=Margin+.5*Land.Size.X && FMath::Abs(D.Y)<=Margin+.5*Land.Size.Y) return true;
            }
            for(int32 I=1;I<Waypoints.Num();++I)
            {
                const FVector2D V=Waypoints[I]-Waypoints[I-1],D=P-Waypoints[I-1];
                const double T=FMath::Clamp(FVector2D::DotProduct(D,V)/FMath::Max(1.,V.SizeSquared()),0.,1.);
                if((D-V*T).Size()<=Margin+.5*WidthCm) return true;
            }
            return false;
        }
    };
    inline bool CheckInputs(const FPlan& P,TArray<FResource>* Resources=nullptr,FLabRoute* Lab=nullptr)
    {
        const FString Docs=FPaths::ProjectDir()/TEXT("docs");
        TArray<uint8> Bytes;
        if (!FFileHelper::LoadFileToArray(Bytes,*(Docs/TEXT("data/materials.csv"))) || Bytes.IsEmpty() ||
            wms::Sha256Hex(std::string(reinterpret_cast<const char*>(Bytes.GetData()),Bytes.Num()))!=
            "cc40118c5800458752d1ce3289c0f9033bce6227f06eb26568cb5378a07812b1") return false;
        const FString Path=Docs/TEXT("TERRALAB-CENTRAL-INTEGRATION-1/ADDITIVE")/
            (FString(UTF8_TO_TCHAR(P.Recipe))+TEXT(".plan.json"));
        if (!FFileHelper::LoadFileToArray(Bytes,*Path) || Bytes.IsEmpty()) return false;
        const std::string Raw(reinterpret_cast<const char*>(Bytes.GetData()),Bytes.Num());
        wms::JValue Plan;
        std::string Code, Detail;
        if (wms::Sha256Hex(Raw)!=P.FileHash || !wms::ParseJsonStrict(Raw,Plan,Code,Detail)) return false;
        const auto* Prov=Plan.Find("provenance");
        if (Prov->Find("world_id")->str!=P.World || Prov->Find("recipe_id")->str!=P.Recipe ||
            Prov->Find("seed")->number_int!=1337 || Prov->Find("units")->Find("length")->str!="mm") return false;
        FLabRoute Layout;
        TArray<FResource> Extra;
        TSet<FString> Keys;
        int Found=0;
        for (const auto& F:Plan.Find("features")->arr)
        {
            const auto& Kind=F.Find("kind")->str;
            if(Lab && Kind=="experiment_station")
            {
                const auto& XY=F.Find("position_mm")->arr;
                const auto* Params=F.Find("params");
                if(XY.size()!=2 || Layout.RadiusCm!=0.) return false;
                Layout.StationCm=FVector2D(XY[0].number_int*.1,XY[1].number_int*.1);
                Layout.RadiusCm=Params->Find("radius_mm")->number_int*.1;
                Layout.LimitK=Params->Find("max_temp_k")->number_int;
            }
            if(Lab && (Kind=="platform" || Kind=="terrain_step" || Kind=="obstacle"))
            {
                const auto& XY=F.Find("position_mm")->arr;
                const auto* Params=F.Find("params");
                if(XY.size()!=2) return false;
                FLabLandform Land;
                Land.Center=FVector2D(XY[0].number_int*.1,XY[1].number_int*.1);
                Land.Disc=Kind=="obstacle";
                if(Land.Disc)
                {
                    Land.RiseCm=Params->Find("radius_mm")->number_int*.1;
                    Land.Size=FVector2D(2.*Land.RiseCm,2.*Land.RiseCm);
                }
                else
                {
                    const auto& Size=Params->Find("size_mm")->arr;
                    if(Size.size()!=2) return false;
                    Land.Size=FVector2D(Size[0].number_int*.1,Size[1].number_int*.1);
                    if(Kind=="terrain_step") Land.RiseCm=Params->Find("height_delta_mm")->number_int*.1;
                }
                if(Kind!="terrain_step")
                    Land.Material=FName(UTF8_TO_TCHAR(F.Find("material_ref")->Find("material_id")->str.c_str()));
                if(Land.Size.X<=0. || Land.Size.Y<=0. || Land.RiseCm<0.) return false;
                Layout.Landforms.Add(Land);
            }
            if(Lab && Kind=="water_body")
            {
                const auto& XY=F.Find("position_mm")->arr;
                const auto* Params=F.Find("params");
                if(XY.size()!=2 || Layout.PoolRadiusCm!=0.) return false;
                Layout.PoolCm=FVector2D(XY[0].number_int*.1,XY[1].number_int*.1);
                Layout.PoolRadiusCm=Params->Find("radius_mm")->number_int*.1;
                Layout.DepthCm=Params->Find("depth_mm")->number_int*.1;
                Layout.PoolK=Params->Find("initial_temp_k")->number_int;
                if(Layout.PoolRadiusCm<=0. || Layout.DepthCm<=0. || Layout.PoolK<=0.) return false;
            }
            if(Lab && Kind=="route")
            {
                if(!Layout.Waypoints.IsEmpty()) return false;
                Layout.WidthCm=F.Find("params")->Find("width_mm")->number_int*.1;
                for(const auto& Point:F.Find("shape")->Find("waypoints_mm")->arr)
                {
                    if(Point.arr.size()!=2 || Layout.Waypoints.Num()>=256) return false;
                    Layout.Waypoints.Emplace(Point.arr[0].number_int*.1,Point.arr[1].number_int*.1);
                }
            }
            if (Kind!="resource_object") continue;
            const auto& Feature=F.Find("id")->str;
            if(Feature!=P.Feature)
            {
                if(!Resources) continue;
                const auto& Pos=F.Find("position_mm")->arr;
                const auto& Extent=F.Find("params")->Find("size_mm")->arr;
                const auto& Material=F.Find("material_ref")->Find("material_id")->str;
                if(Pos.size()!=2 || Extent.size()!=2 || Extent[0].number_int<=0 ||
                    Extent[0].number_int!=Extent[1].number_int ||
                    Material.empty() || Material.size()>128) return false;
                const auto Hash=wms::Sha256Hex(Feature).substr(0,20);
                FResource Entry;
                Entry.Material=UTF8_TO_TCHAR(Material.c_str());
                Entry.Id=FString(TEXT("WGS_"))+UTF8_TO_TCHAR(Hash.c_str());
                if(Keys.Contains(Entry.Id)) return false;
                Keys.Add(Entry.Id);
                Entry.Xcm=Pos[0].number_int*.1;
                Entry.Ycm=Pos[1].number_int*.1;
                Entry.SideCm=Extent[0].number_int*.1;
                Extra.Add(MoveTemp(Entry));
                continue;
            }
            const auto& XY=F.Find("position_mm")->arr;
            const auto& Size=F.Find("params")->Find("size_mm")->arr;
            const auto* Mat=F.Find("material_ref");
            if (XY[0].number_int!=P.Xmm || XY[1].number_int!=P.Ymm ||
                Size[0].number_int!=P.SideMm || Size[1].number_int!=P.SideMm ||
                Mat->Find("material_id")->str!="Copper" ||
                Mat->Find("row_sha256")->str!="b0bb06071b6e7ff061dcc87afecde5ac24444834496f9f8371edb23cc1bfe170") return false;
            ++Found;
        }
        // Author exclusions in the pinned plans' source recipes.
        const int32 Half=P.SideMm/2;
        const bool Metal=std::string(P.Recipe)=="metal_lab";
        if (P.Xmm-Half<(Metal?0:1200) || P.Ymm-Half<0 || P.Xmm+Half>(Metal?12000:24000) ||
            P.Ymm+Half>(Metal?12000:16000)) return false;
        const int32 DX=FMath::Max(0,FMath::Abs(P.Xmm-11000)-Half);
        const int32 DY=FMath::Max(0,FMath::Abs(P.Ymm-11000)-Half);
        if(Found!=1 || (Metal && DX*DX+DY*DY<=900*900)) return false;
        if(Lab)
        {
            if(Layout.RadiusCm<=0. || Layout.LimitK<=0. || Layout.WidthCm<=0. ||
                Layout.Waypoints.Num()<2 || !Layout.Waypoints.Last().Equals(Layout.StationCm,.01)) return false;
            *Lab=MoveTemp(Layout);
        }
        if(Resources)
        {
            if(Extra.Num()>512) return false;
            Extra.Sort([](const FResource& A,const FResource& B){return A.Id<B.Id;});
            *Resources=MoveTemp(Extra);
        }
        return true;
    }
}
