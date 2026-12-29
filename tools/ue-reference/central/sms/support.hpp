#pragma once
#include <cmath>
#include <vector>
#include <cstddef>

// SI, one guided rigid body, symmetric compliance limit. No engine state.
namespace TerraSupportLab {
enum class Fault { None, Gravity, Reaction, Mass, Impulse, Stable, Motion, Scale };
struct Support { double x; bool attached=true; };
struct Beam {
    std::vector<Support> supports{{-.75},{.75}};
    double mass=20., z=1.05, v=0., time=0., hit=-1., dissipated=0.;
    double gravityJ=0., supportJ=0., impactJ=0., floorJ=0., angularJ=0.;
    double guide=0., reaction=0., floorForce=0.;
    bool grounded=false, reached=false;
    Fault fault=Fault::None;
    explicit Beam(Fault f=Fault::None):fault(f) {
        if(f==Fault::Mass){mass*=2.; reached=true;}
        if(f==Fault::Scale){z*=100.; reached=true;}
    }
    bool detach(std::size_t i){
        if(i>=supports.size() || !supports[i].attached || grounded || v!=0.) return false;
        supports[i].attached=false;
        return true;
    }
    double energy() const { return mass*(9.81*(z-.05)+.5*v*v); }
    bool step(double dt) {
        if(!(dt>0.) || !std::isfinite(dt)) return false;
        double g=9.81;
        if(fault==Fault::Gravity){g=0.; reached=true;}
        const double weight=mass*g;
        gravityJ-=weight*dt;
        unsigned active=0;
        for(auto& s:supports) active+=s.attached;
        if(fault==Fault::Stable && active==supports.size()){active=0; reached=true;}
        guide=reaction=floorForce=0.;
        if(active){
            reaction=weight/active;
            double moment=0.;
            for(auto& s:supports) if(s.attached) moment+=s.x*reaction;
            guide=-moment;
            angularJ+=(guide+moment)*dt;
            if(fault==Fault::Reaction) reached=true;
            else supportJ+=active*reaction*dt;
        } else if(grounded){
            floorJ+=weight*dt;
            floorForce=weight;
        } else {
            // Solve the remaining gap, not an absolute pre-set impact time.
            const double gap=z-.05;
            const double closing=std::sqrt(v*v+2.*g*gap)-v;
            if(closing>0. && 2.*gap<=dt*closing) {
                const double tau=2.*gap/closing;
                const double incident=v-g*tau;
                hit=time+tau;
                impactJ-=mass*incident;
                if(fault==Fault::Impulse){impactJ*=2.;reached=true;}
                dissipated+=.5*mass*incident*incident;
                z=.05; v=0.; grounded=true;
                floorJ+=weight*(dt-tau);
                floorForce=weight;
            } else {
                z+=v*dt-.5*g*dt*dt;
                v-=g*dt;
            }
        }
        if(fault==Fault::Motion){z+=.001;reached=true;}
        time+=dt;
        return true;
    }
};
}

