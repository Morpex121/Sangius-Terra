#pragma once

// SI, independent of engine types so isolated and live solvers use the same law.
namespace PhysicalUnits
{
    constexpr double StefanBoltzmann = 5.670374419e-8; // W m^-2 K^-4
    constexpr double BlackBodyFluxWm2(double Hot,double Cold)
    {
        return StefanBoltzmann*(Hot-Cold)*(Hot+Cold)*(Hot*Hot+Cold*Cold);
    }
}
