#include "uct.hpp"
#include <cstdio>
using namespace uct;
static double my_ke(const State& s) {
    const double m = s.mass_kg; if (!(m > 0)) return 0;
    const Vec3 v = s.momentum_kgms / m;
    const Vec3 Lc = s.angular_momentum_kgm2s - s.com_m.cross(s.momentum_kgms);
    Mat3 inv; double ke = 0.5*m*v.norm2();
    if (s.inertia_kgm2.inverse(inv)) { Vec3 w = inv*Lc; ke += 0.5*w.dot(s.inertia_kgm2*w); }
    return ke;
}
int main(){
  std::vector<MassPoint> pts = {{0.5, Vec3(0,0,0)}, {0.5, Vec3(0.2,0,0)}};
  State rod = from_mass_points(pts, Vec3(0,0,0), Vec3(0,1,0), 0.0, 0.0, 0.001);
  printf("validate=%s\n", validate(rod).c_str());
  printf("com=(%.3f,%.3f,%.3f) I=%.5g %.5g %.5g L=(%.3f,%.3f,%.3f) ke_my=%.6g\n",
    rod.com_m.x,rod.com_m.y,rod.com_m.z, rod.inertia_kgm2.m[0][0],rod.inertia_kgm2.m[1][1],rod.inertia_kgm2.m[2][2],
    rod.angular_momentum_kgm2s.x,rod.angular_momentum_kgm2s.y,rod.angular_momentum_kgm2s.z, my_ke(rod));
  Derived d; std::string e; derive(rod,d,e);
  printf("uct ke=%.6g omega=(%.3f,%.3f,%.3f)\n", d.kinetic_J, d.omega_rad_s.x,d.omega_rad_s.y,d.omega_rad_s.z);
  std::vector<int> g = {0,1};
  SplitResult sp = split_by_mass_points(rod, pts, g, 2, Policy::AllowEnergyChannel);
  printf("split ok=%d code=%s channels=%zu Echan=%.6g\n",(int)sp.ok, sp.code.c_str(), sp.channels.size(), sp.energy_channel_J);
  for (size_t i=0;i<sp.children.size();++i){ auto&c=sp.children[i];
    Derived cd; std::string ce; derive(c,cd,ce);
    printf(" child %zu m=%.3f U=%.6g P=(%.3f,%.3f,%.3f) L=(%.3f,%.3f,%.3f) ke_uct=%.6g ke_my=%.6g err=%s\n",
      i,c.mass_kg,c.internal_energy_J,c.momentum_kgms.x,c.momentum_kgms.y,c.momentum_kgms.z,
      c.angular_momentum_kgm2s.x,c.angular_momentum_kgm2s.y,c.angular_momentum_kgm2s.z, cd.kinetic_J, my_ke(c), ce.c_str());
  }
  MergeResult mg = merge(sp.children, Policy::AllowEnergyChannel);
  printf("merge ok=%d code=%s E=%.6g\n",(int)mg.ok,mg.code.c_str(), mg.ok? mg.merged.internal_energy_J+my_ke(mg.merged):0.0);
  return 0;
}
