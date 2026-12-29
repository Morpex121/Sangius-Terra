#pragma once
#include "SMS/SmsFEM.h"

namespace SmsNative
{
    // Plane-stress strip between pin and roller. The central load point is
    // resolved by distributing a unit force to the two adjacent top nodes.
    struct FSmsYardResponse
    {
        double Span=0.,Height=0.,Width=0.,Young=0.,Station=0.;
        double DisplacementPerN=0.,TensionPaPerN=0.;
        bool Ready=false;

        bool Resolve(double L,double H,double B,double E,double LoadPosition)
        {
            if(!(L>0. && H>0. && B>0. && E>0. && LoadPosition>=0. && LoadPosition<=1.) ||
                !std::isfinite(L+H+B+E)) return false;
            if(Height==H && Width==B && Young==E && std::abs(L-Span)<.0005 &&
                std::abs(Station-LoadPosition)<.0005) return Ready;
            Span=L; Height=H; Width=B; Young=E; Station=LoadPosition;
            Ready=false;
            constexpr int Nx=12,Ny=3;
            constexpr double Nu=.3;
            std::vector<FVec2> Nodes;
            std::vector<std::array<int,4>> Topology;
            FSmsQ4Mesh Mesh;
            if(!SmsBuildQ4RectMesh(L,H,Nx,Ny,E,Nu,B,Nodes,Topology) ||
                !Mesh.Build(Nodes,Topology,E,Nu,B)) return false;
            const auto Nd=Nodes.size()*2;
            std::vector<char> Fixed(Nd,0);
            Fixed[0]=Fixed[1]=Fixed[2*Nx+1]=1;
            std::vector<double> Values(Nd,0.),Forces(Nd,0.),U;
            const double X=LoadPosition*Nx;
            const int Left=X>=Nx ? Nx-1 : static_cast<int>(X);
            const int Dof=2*(Ny*(Nx+1)+Left)+1;
            Forces[Dof]=-(1.-(X-Left));
            Forces[Dof+2]=-(X-Left);
            std::vector<std::array<double,4>> Damage(Topology.size(),std::array<double,4>{});
            FSmsSolveOutcome Outcome;
            if(!Mesh.SolveDirichlet(Damage,Fixed,Values,Forces,U,Outcome) || U.size()!=Nd) return false;
            DisplacementPerN=Forces[Dof]*U[Dof]+Forces[Dof+2]*U[Dof+2];
            std::vector<std::array<double,3>> Strains;
            Mesh.GpStrain(U,Strains);
            TensionPaPerN=0.;
            for(const auto& Strain:Strains)
            {
                std::array<double,3> Stress{};
                SmsMat3Vec(Mesh.D0,Strain,Stress);
                const double Mean=.5*(Stress[0]+Stress[1]);
                const double Half=.5*(Stress[0]-Stress[1]);
                const double Principal=Mean+std::sqrt(Half*Half+Stress[2]*Stress[2]);
                if(!std::isfinite(Principal)) return false;
                if(Principal>TensionPaPerN) TensionPaPerN=Principal;
            }
            Ready=DisplacementPerN>0. && std::isfinite(DisplacementPerN) && TensionPaPerN>0.;
            return Ready;
        }
    };
}
