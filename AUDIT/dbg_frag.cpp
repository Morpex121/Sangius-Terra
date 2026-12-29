#include "scene_ops.hpp"
#include <cstdio>
using namespace comp;
int main(){
  World w = make_world(); w.Vsrc=150.0; w.Q_cool_offer=20.0;
  for(int f=0;f<600;++f) world_frame(w, 1.0/60.0);
  printf("T=%.3f U=%.3f x=%.4f mv=%.4g steps=%llu\n", w.ts.T, w.ts.U, w.ts.x, w.ts.m_v, w.ts.steps);
  comp2::DestructionReport r = comp2::destroy(w, {0.5,0.3,0.2});
  printf("destroy ok=%d code=%s frags=%zu\n", (int)r.ok, r.code.c_str(), r.fragments.size());
  auto f0 = r.fragments[0];
  printf("frag0 m=%.3f mv=%.4g T=%.3f U=%.3f x=%.4f\n", f0.fluid.m_l+f0.fluid.m_v, f0.fluid.m_v, f0.fluid.T, f0.fluid.U, f0.fluid.x);
  thermo::StepReport sr = thermo::step(f0.tp, f0.fluid, 1e-4, 1.0, 0.0);
  printf("step ok=%d reason=%s Qin=%.3g rej=%.3g T=%.6f U=%.6f\n", (int)sr.ok, sr.reason.c_str(), sr.Q_in, sr.Q_rejected_hi, f0.fluid.T, f0.fluid.U);
  return 0;
}
