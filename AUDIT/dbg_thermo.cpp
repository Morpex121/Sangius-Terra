#include "thermo_cycle.hpp"
#include <cstdio>
using namespace thermo;
int main(){
  Params p; p.piston_mass=10.0; p.piston_area=0.01; p.p_ext=101325.0; p.piston_drag=200.0;
  p.x_min=0.01; p.x_max=2.0;
  for (double dt : {4e-4, 2e-4, 1e-4, 5e-5}) {
    State s = make_state(p, 1.0, 0.0, 293.15, 0.1, 0.0);
    const State s0 = s;
    int nh = int(300.0/dt), nc = int(300.0/dt);
    int stop=0, lim=0, ref=0;
    for (int i=0;i<nh+nc;++i){ StepReport r = step(p,s,dt,(i<nh)?2000.0*dt:0.0,(i>=nh)?1000.0*dt:0.0);
      if(!r.ok) ref++; if(r.clamped_piston) stop++; if(r.limited_by_energy) lim++; }
    printf("dt=%g T=%.12f x=%.9f mv=%.10g cl=%.3g stops=%d lim=%d refused=%d steps=%llu\n",
      dt, s.T, s.x, s.m_v, closure(p,s0,s), stop, lim, ref, s.steps);
  }
  // zero mass
  State z; z.m_l=0; z.m_v=0; z.U=0; z.T=300; z.x=0.1;
  StepReport r = step(p,z,1e-3,0,0);
  printf("zero-mass: ok=%d reason='%s' T=%g U=%g\n",(int)r.ok,r.reason.c_str(),z.T,z.U);
  return 0;
}
