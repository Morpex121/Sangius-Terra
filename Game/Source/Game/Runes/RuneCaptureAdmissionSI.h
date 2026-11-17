#pragma once
#include "RuneAggregateSI.h"
#include <cmath>

namespace RuneCaptureSI {
// Conservative world-space AABB admission in SI. The entire box must fit;
// intersection/contact alone is not whole-body admission. No epsilon expansion.
inline bool WholeBodyInsideSphere(const RuneAggregateSI::FVector& Minimum,
 const RuneAggregateSI::FVector& Maximum, const RuneAggregateSI::FVector& Center,
 double RadiusMeters) {
 using namespace RuneAggregateSI;
 if (!Finite(Minimum) || !Finite(Maximum) || !Finite(Center) ||
     !Finite(RadiusMeters) || RadiusMeters<=0 || Minimum.X>Maximum.X ||
     Minimum.Y>Maximum.Y || Minimum.Z>Maximum.Z) return false;
 // hypot avoids squared-distance overflow. Overflowing coordinate differences
 // fail closed; never turn an unrepresentable distance into acceptance.
 const double X=std::fmax(std::abs(Minimum.X-Center.X),std::abs(Maximum.X-Center.X));
 const double Y=std::fmax(std::abs(Minimum.Y-Center.Y),std::abs(Maximum.Y-Center.Y));
 const double Z=std::fmax(std::abs(Minimum.Z-Center.Z),std::abs(Maximum.Z-Center.Z));
 const double Distance=std::hypot(X,Y,Z);
 return Finite(Distance) && Distance<=RadiusMeters;
}
}
