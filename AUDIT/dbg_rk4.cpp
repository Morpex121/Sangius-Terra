#include "em_core.hpp"
#include <cstdio>
using namespace em;
int main(){
  auto run = [](int n, double R, double L, double te) {
    const double dt=te/n;
    LoopInDipole l; l.x=0.2; l.v=-5.0; l.I=0.0; l.L=L; l.R=R; l.mp=0.01; l.A=0.01; l.m0=1.0;
    for (int i=0;i<n;++i) loop_step(l, dt, [](double){return 0.0;}, i*dt);
    return l; };
  for (double L : {1e-6, 1e-5}) for (double R : {1.0, 0.1, 0.01}) {
    double tau = L/R, te = 20*tau;
    int n1=int(te/(1.0*tau)); if(n1<10) n1=10;
    int n2=2*n1, n3=4*n1, n4=8*n1;
    double i1=run(n1,R,L,te).I, i2=run(n2,R,L,te).I, i3=run(n3,R,L,te).I, i4=run(n4,R,L,te).I;
    printf("L=%g R=%g n1=%d: I4=%.6g d1=%.3g d2=%.3g d3=%.3g ratios=%.3g %.3g\n", L,R,n1,i4,
      std::abs(i1-i2), std::abs(i2-i3), std::abs(i3-i4), std::abs(i1-i2)/std::abs(i2-i3), std::abs(i2-i3)/std::abs(i3-i4));
  }
  return 0;
}
