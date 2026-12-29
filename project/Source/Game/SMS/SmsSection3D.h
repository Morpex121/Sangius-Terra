#pragma once
#include <algorithm>
#include <cmath>

namespace SmsNative
{
    // Section resultants in local axes. Bounds are for solid, uniform,
    // rectangular sections, in SI. No second motion solver or applied forces.
    struct FRectangularLoad
    {
        double WidthM=0.,HeightM=0.;
        double AxialN=0.,TransverseN=0.;
        double FlatNm=0.,EdgeNm=0.,TwistNm=0.;
        double ThermalPa=0.,IndependentEstimatePa=0.;
    };

    struct FSectionStress
    {
        double NormalPa=0.,ShearPa=0.,TorsionPa=0.,PeakPa=0.;
    };

    // Saint-Venant solution at the midpoint of the longer side. B >= H.
    // Normalize by H before summing to avoid large powers of the aspect ratio.
    inline double SmsRectTorsionPa(double Width,double Height,double Moment)
    {
        if(Moment==0.) return 0.;
        const double B=std::max(Width,Height),H=std::min(Width,Height);
        constexpr double Pi=3.14159265358979323846;
        double Rigidity=0.,Surface=0.;
        for(int I=1;I<64;I+=2)
        {
            const double N=I,Q=std::exp(-.5*Pi*N*(B/H)),N2=N*N;
            Rigidity+=(1.-Q*Q)/((1.+Q*Q)*N2*N2*N);
            Surface+=2.*Q/((1.+Q*Q)*N2);
        }
        const double J=B*H*H*H/3.*(1.-192.*H*Rigidity/(Pi*Pi*Pi*Pi*Pi*B));
        return std::abs(Moment)*H*(1.-8.*Surface/(Pi*Pi))/J;
    }

    inline bool SmsSectionEnvelope(const FRectangularLoad& A,FSectionStress& Result)
    {
        const double B=A.WidthM,H=A.HeightM;
        if(!(B>0. && H>0.) || !std::isfinite(B+H+A.AxialN+A.TransverseN+
            A.FlatNm+A.EdgeNm+A.TwistNm+A.ThermalPa+A.IndependentEstimatePa)) return false;
        FSectionStress Out;
        // The interface can supply either endpoint's reaction. Bound both
        // signs of axial force and both possible bending directions.
        Out.NormalPa=(std::abs(A.AxialN)+6.*(std::abs(A.FlatNm)/H+std::abs(A.EdgeNm)/B))/(B*H);
        Out.ShearPa=1.5*std::abs(A.TransverseN)/(B*H);
        Out.TorsionPa=SmsRectTorsionPa(B,H,A.TwistNm);
        // Conservative upper envelope. Peak shear and peak bending need
        // not be colocated. FEM and thermal estimates remain separate.
        const double Half=.5*Out.NormalPa;
        Out.PeakPa=std::max({Half+std::hypot(Half,Out.ShearPa+Out.TorsionPa),
            A.ThermalPa,A.IndependentEstimatePa});
        if(!std::isfinite(Out.PeakPa)) return false;
        Result=Out;
        return true;
    }
}
