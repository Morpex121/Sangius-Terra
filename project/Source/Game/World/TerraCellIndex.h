#pragma once
// H-A CellIndex, adapted for owner-local dense slots. This index owns no
// physical state. The caller verifies exact radius and liveness at dispatch.
#include <cstdint>
#include <cmath>
#include <vector>
#include <unordered_map>
#include <algorithm>
namespace TerraActivity
{
struct FCell
{
    int32_t X=0,Y=0,Z=0;
    bool operator==(const FCell&) const = default;
};
struct FHash
{
    size_t operator()(const FCell& K) const
    {
        return size_t(uint32_t(K.X))*73856093u ^ size_t(uint32_t(K.Y))*19349663u ^ size_t(uint32_t(K.Z))*83492791u;
    }
};
class FCellIndex
{
    struct FSlot { FCell Key; int32_t Position=-1; };
    std::unordered_map<FCell,std::vector<int32_t>,FHash> Cells;
    std::vector<FSlot> Slots;
    double Width=0.;
    bool Key(double X,double Y,double Z,FCell& Out) const
    {
        if(!(Width>0. && std::isfinite(Width))) return false;
        const double A=std::floor(X/Width),B=std::floor(Y/Width),C=std::floor(Z/Width);
        if(!(std::abs(A)<=2.e9 && std::abs(B)<=2.e9 && std::abs(C)<=2.e9)) return false;
        Out={int32_t(A),int32_t(B),int32_t(C)};
        return true;
    }
public:
    void Reset(double NewWidth)
    {
        Cells.clear();
        Slots.clear();
        Width=NewWidth;
    }
    void Remove(int32_t Id)
    {
        if(Id<0 || size_t(Id)>=Slots.size() || Slots[Id].Position<0) return;
        auto& S=Slots[Id];
        const auto It=Cells.find(S.Key);
        auto& V=It->second;
        Slots[V.back()].Position=S.Position;
        V[S.Position]=V.back();
        V.pop_back();
        S.Position=-1;
        if(V.empty()) Cells.erase(It);
    }
    bool Upsert(int32_t Id,double X,double Y,double Z)
    {
        if(Id<0 || Id>16777215) return false;
        FCell K;
        if(!Key(X,Y,Z,K)) { Remove(Id); return false; }
        if(size_t(Id)>=Slots.size()) Slots.resize(size_t(Id)+1);
        auto& S=Slots[Id];
        if(S.Position>=0 && S.Key==K) return true;
        Remove(Id);
        auto& V=Cells[K];
        S.Key=K;
        S.Position=int32_t(V.size());
        V.push_back(Id);
        return true;
    }
    // False means explicit dense fallback. No partial visitors on refusal.
    template<class Visitor>
    bool Query(double X,double Y,double Z,double R,Visitor Visit) const
    {
        FCell A,B;
        if(!(R>=0.) || !Key(X-R,Y-R,Z-R,A) || !Key(X+R,Y+R,Z+R,B)) return false;
        const double Count=(double(B.X)-A.X+1.)*(double(B.Y)-A.Y+1.)*(double(B.Z)-A.Z+1.);
        if(Count>4096. || Count>double(Cells.size())*8.+27.) return false;
        for(int32_t I=A.X;I<=B.X;++I)
            for(int32_t J=A.Y;J<=B.Y;++J)
                for(int32_t K=A.Z;K<=B.Z;++K)
                {
                    const auto It=Cells.find({I,J,K});
                    if(It!=Cells.end()) for(int32_t Id:It->second) Visit(Id);
                }
        return true;
    }
};
}
