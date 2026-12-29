#include "C:/Users/Hasee/Desktop/projekt/Game-Structural-Matter-RD-3/Game/docs/STRUCTURAL-MATTER-RD-3/src/structural_rd/SmsCore.hpp"
int main(){
 sms_core::EnergyLedger e{};
#ifdef SMS_LINK
 sms_core::Rod1D r; r.static_solve(0,0.01,e);
#endif
 return e.drift_J!=0.;
}
