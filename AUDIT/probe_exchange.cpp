#include "uct.hpp"
#include "uct_adapters.hpp"
#include <cstdio>
using namespace uct;
int main(){
  adapters::AmBody b; b.mass_kg = 2.0; b.com_m = Vec3(1,0,0); b.velocity_m_s = Vec3(0,0,0);
  b.inertia_kgm2 = Mat3::identity(); b.id = 1;
  State s = adapters::am_to_state(b);
  printf("am_to_state: composition.size=%zu validate='%s'\n", s.composition.size(), validate(s).c_str());
  Ledger led; std::string code;
  Exchange ex; ex.mass_kg = 0.5; ex.internal_energy_J = 100.0;
  bool ok = apply_exchange(s, ex, led, code);
  printf("apply_exchange on AM body: ok=%d code=%s\n", (int)ok, code.c_str());
  // and on a state from from_mass_points
  std::vector<MassPoint> pts = {{1.0, Vec3(0,0,0)}};
  State s2 = from_mass_points(pts, Vec3(0,0,0), Vec3(0,0,0), 0, 0, 0.01);
  ok = apply_exchange(s2, ex, led, code);
  printf("apply_exchange on from_mass_points body: ok=%d code=%s\n", (int)ok, code.c_str());
  // SPH particle
  adapters::SphParticle p; p.mass_kg = 0.01; p.pos_m = Vec3(0,0,0); p.vel_m_s = Vec3(0,0,0);
  State s3 = adapters::sph_to_state(p);
  printf("sph_to_state: composition.size=%zu validate='%s'\n", s3.composition.size(), validate(s3).c_str());
  ok = apply_exchange(s3, ex, led, code);
  printf("apply_exchange on SPH body: ok=%d code=%s\n", (int)ok, code.c_str());
  return 0;
}
