// Standalone checks use the same production headers as the world.
#include "AM/Convergence/SteamDrive.h"
#include "AM/Convergence/uct.hpp"
#include "AM/Convergence/ConservativeTransfer.h"
#include <cassert>
#include <cstdio>
struct Chamber {
    double X=.01, Vapor=0, Speed=0, Kelvin=293.15, Energy=0, Heat=0, Work=0, Stop=0, Elapsed=0, RadiatedJ=0;
};
int main(){
    uct::State s; s.mass_kg=1.e-9;
    uct::Exchange e; e.charge_C=-.2;
    uct::Ledger ledger; std::string err;
    assert(uct::apply_exchange(s,e,ledger,err) && s.charge_C==-.2);
    e.composition={{1,1.e-10}};
    assert(!uct::apply_exchange(s,e,ledger,err) && ledger.events==1 && s.charge_C==-.2);
    s.mode=uct::CompositionMode::Unknown; e.composition.clear(); e.mass_kg=.1;
    assert(!uct::apply_exchange(s,e,ledger,err));
    s.mode=uct::CompositionMode::Known; s.composition={{1,.99e-9}};
    assert(!uct::validate(s).empty()); s.composition[0].mass_kg=s.mass_kg;
    e.mass_kg=1.e-10; e.composition={{1,e.mass_kg}};
    assert(uct::apply_exchange(s,e,ledger,err) && ledger.events==2);
    assert(!TerraTransfer::AuditCharge(1.,300.,1.e-15,0.));
    assert(TerraTransfer::AuditCharge(1.,300.,-1.e-15,-1.e-15));
    assert(std::abs(TerraTransfer::JouleHeat(.5,8.,.5)-4.)<1.e-12);
    thermo::State empty;
    assert(!thermo::step({},empty,.01,1.,0.).ok && empty.steps==0 && empty.U==0.);
    em::LoopInDipole loop; loop.L=1.e-25; loop.I=1.;
    int calls=0; auto force=[&](double){ ++calls; return 0.; };
    assert(!em::loop_step(loop,.1,force).ok && loop.I==1. && calls==0);
    loop.L=.001; loop.R=.1; loop.m0=0.;
    assert(em::loop_step(loop,.1,force).ok && std::abs(loop.I-std::exp(-10.))<1.e-6);
    for (double mass : {1.e-9,1.e6}) {
        std::vector<uct::MassPoint> points={{mass*.5,{-1.,0.,0.}},{mass*.5,{1.,0.,0.}}};
        auto body=uct::from_mass_points(points,{.2,0.,0.},{0.,0.,.5},-1.e-15,2.*mass);
        body.mode=uct::CompositionMode::Known; body.composition={{1,mass}};
        const auto cut=uct::split_by_mass_points(body,points,{0,1},2,uct::Policy::Strict);
        assert(cut.ok && cut.children.size()==2);
        auto coarse=uct::merge(cut.children,uct::Policy::Strict);
        assert(coarse.ok && coarse.merged.charge_C==body.charge_C &&
            coarse.merged.composition[0].mass_kg==mass && coarse.merged.mass_kg==mass);
        auto detail=uct::split_by_mass_points(coarse.merged,points,{0,1},2,uct::Policy::Strict);
        assert(detail.ok && uct::audit(body,detail.children).max()<1.e-8);
        detail.children[0].charge_C=0.;
        assert(uct::audit(body,detail.children).charge>.4);
        detail.children[0].composition.clear();
        assert(!uct::merge(detail.children,uct::Policy::Strict).ok);
    }
    Chamber d;
    for(int i=0;i<50;i++) assert(TerraDrive::Advance(d,.1,true));
    assert(d.Work>0. && d.Vapor>0. && d.Heat==10000.);
    auto saved=d;
    assert(!TerraDrive::Advance(d,1.,true) && d.Heat==saved.Heat && d.X==saved.X);
    assert(TerraDrive::Advance(d,.02,false) && d.Heat==saved.Heat);
    assert(TerraDrive::Advance(saved,.02,false) && d.X==saved.X);
    std::printf("PASS X1 x3, tiny masses, charge, Joule, bounded RK4, resume, drive T=%.6f K vapor=%.9g kg P=%.9g Pa W=%.9g J\n", d.Kelvin,d.Vapor,TerraDrive::Pressure(d),d.Work);
}
