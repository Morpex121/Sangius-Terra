#include "support.hpp"
#include <iostream>
#include <iomanip>
#include <algorithm>
using TerraSupportLab::Beam;
using TerraSupportLab::Fault;
int main(){
    std::cout<<std::setprecision(17);
    std::cout<<"fault,case,hz,i,time,mass,z,v,R,guide,floorForce,toi,Jg,Js,Ji,Jf,Jangular,K,U,D,energyDrift,reached,valid\n";
    bool ok=true;
    for(int f=0;f<=7;++f){
        bool passed=true,seen=false;
        for(int mode=0;mode<3;++mode) for(int hz:{60,120,240}){
            Beam b(static_cast<Fault>(f));
            if(b.detach(2) || b.step(0.) || b.step(-1.)) return 2;
            for(int j=0;j<mode;++j) if(!b.detach(j) || b.detach(j)) return 3;
            const double toi=std::sqrt(2./9.81);
            for(int i=1;i<=hz;++i){
                if(!b.step(1./hz)) return 4;
                const double t=double(i)/hz;
                const bool free=mode==2, hit=free && t>=toi;
                const double pos=free?std::max(.05,1.05-4.905*t*t):1.05;
                const double u=free && !hit?-9.81*t:0.;
                const double drift=(b.energy()+b.dissipated-196.2)/196.2;
                auto near=[](double a,double c){return std::isfinite(a)&&std::abs(a-c)<=1.e-8;};
                bool valid=near(b.mass,20.) && near(b.z,pos) && near(b.v,u) && near(b.time,t)
                  && near(b.hit,hit?toi:-1.) && near(b.reaction,free?0.:196.2/(2-mode))
                  && near(b.guide,mode==1?-147.15:0.) && near(b.angularJ,0.)
                  && near(b.impactJ,hit?20.*std::sqrt(19.62):0.) && near(b.floorForce,hit?196.2:0.)
                  && near(b.dissipated,hit?196.2:0.) && near(drift,0.)
                  && near(b.mass*b.v,b.gravityJ+b.supportJ+b.impactJ+b.floorJ)
                  && b.grounded==hit;
                passed&=valid; seen|=b.reached;
                std::cout<<f<<','<<mode<<','<<hz<<','<<i<<','<<b.time<<','<<b.mass<<','<<b.z<<','<<b.v<<','
                  <<b.reaction<<','<<b.guide<<','<<b.floorForce<<','<<b.hit<<','<<b.gravityJ<<','<<b.supportJ<<','
                  <<b.impactJ<<','<<b.floorJ<<','<<b.angularJ<<','<<.5*b.mass*b.v*b.v<<','<<b.mass*9.81*(b.z-.05)
                  <<','<<b.dissipated<<','<<drift<<','<<b.reached<<','<<valid<<'\n';
            }
            b=Beam();
            if(b.time!=0. || b.grounded || b.impactJ!=0. || !b.supports[0].attached || !b.supports[1].attached) return 5;
        }
        std::cerr<<"fault="<<f<<" seen="<<seen<<" valid="<<passed<<'\n';
        ok&= f==0?passed:seen&&!passed;
    }
    return ok?0:1;
}
