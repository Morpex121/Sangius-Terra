import pathlib
import sys
import unittest

PKG = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(PKG / "tools"))
import prec_lib as pl
import oracle_prec as op


class TestPrecisionCore(unittest.TestCase):
    def test_formats_roundtrip_and_overflow(self):
        self.assertEqual(pl.FP32Fmt().rnd(1.0), 1.0)
        self.assertTrue(math_is_inf(pl.FP16Fmt().rnd(1039597.0)))
        self.assertTrue(math_is_inf(pl.FP16Fmt().rnd(70000.0)))
        self.assertEqual(pl.BF16Fmt().rnd(1.0), 1.0)

    def test_fixed_overflow_refused(self):
        f = pl.FixedFmt("INT16", 1e-3, 16, True)
        with self.assertRaises(OverflowError):
            f.rnd(293.0)

    def test_decimal_h_phase(self):
        T, ph, sf, lf, gf = op.d_T_phase_of_h(op.WATER["cs"] * op.WATER["tm"] + op.WATER["lf"] / 2)
        self.assertEqual(ph, "Solid")
        self.assertAlmostEqual(float(sf), 0.5)
        self.assertEqual(float(T), 273.0)

    def test_residual_accumulator_beats_fp32(self):
        a = pl.MixedResidualAccumulator(pl.FP32Fmt(), 293.0)
        b = pl.SimpleAccumulator(pl.FP32Fmt(), 293.0)
        for _ in range(10000):
            a.add(0.037); b.add(0.037)
        self.assertLess(abs(a.value() - 663.0), 1e-6)
        self.assertGreater(abs(b.value() - 663.0), 1e-3)


def math_is_inf(x):
    return x == float("inf") or x == float("-inf")


if __name__ == "__main__":
    unittest.main()
