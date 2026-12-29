# PERFORMANCE — Gate F (Python CPU only; NOT C++/GPU timing)

Protocol frozen in SPEC.md: warmup 2, repeats 15, p50/p95, same discrete system and accuracy.
Environment: Python 3.14.7, numpy 2.5.2, scipy 1.18.1, Windows (platform in raw/benchmarks.json).
Raw data: `raw/benchmarks.json`. **These are Python CPU measurements only; they do not promise FPS
in UE/C++/GPU and are not a substitute for C++ benchmarks on the RTX 3060 Laptop / i5 10th gen.**

## 1. Conduction chain (Dirichlet 1V/0V, variable G, tol scaled residual 1e-10)

| N | sparse direct p50 ms (p95) | banded Thomas p50 (p95) | PCG-Jacobi p50 (p95), iters | production-like GS8 p50, residual scaled |
|---|---|---|---|---|
| 64 | 0.062 (0.065) | 0.052 (0.058) | 2.065 (2.461), 63 | 0.448, 0.0294 (NOT converged) |
| 128 | 0.072 (0.077) | 0.031 (0.034) | 4.285 (5.760), 127 | 0.981, 0.0280 |
| 256 | 0.103 (0.115) | 0.035 (0.047) | 10.368 (13.183), 255 | 1.860, 0.0275 |
| 512 | 0.158 (0.161) | 0.041 (0.043) | 20.195 (25.150), 511 | 4.092, 0.0272 |
| 1024 | 0.485 (0.522) | 0.052 (0.055) | 43.796 (49.384), 1023 | 7.436, 0.0271 |

Observations: structure-aware banded Thomas is fastest and O(N); sparse direct also good; PCG for 1D
Laplacian needs ~N iterations (condition ~N²); fixed 8-sweep GS (production idiom) is not at the same
accuracy (residual ~0.027) and therefore fails the tolerance gate (benchmarks marked meets_tol false).

## 2. Poisson 2D variable-coefficient manufactured (-div((1+99x) grad u)=f, exact sine)

| n (unknowns) | sparse direct p50 ms (p95), rel L2 | PCG-Jacobi p50 (p95), iters, rel L2 | Jacobi stationary p50 (p95), iters, rel L2 |
|---|---|---|---|
| 16 (225) | 0.367 (0.370), 0.02694 | 0.588 (0.707), 17, 0.02694 | 14.227 (14.411), 1257, 0.02694 |
| 24 (529) | 0.980 (1.000), 0.01575 | 1.176 (1.207), 30, 0.01575 | 39.916 (40.447), 2875, 0.01575 |
| 32 (961) | 1.907 (1.937), 0.01055 | 1.811 (1.839), 43, 0.01055 | 85.192 (86.015), 5154, 0.01055 |

All approaches converge to same residual tol 1e-10 and same rel L2 error (strong contrast 1..100
variable coefficient; convergence order ~1.1 in h from boundary treatment on this variable-coeff
fixture, still consistent across solvers). PCG-Jacobi is comparable to direct at small N here and scales
better in memory; stationary Jacobi scales poorly (iterations grow ~N^1.4/2); peak memory direct
(tracemalloc) 0.005/0.007/0.011 MB on these tiny grids (will matter on larger patches).

## 3. MNA RC ladder transient (63 R, 63 C, 100 trapezoidal steps)

| Approach | p50 total ms | p95 total ms |
|---|---|---|
| dense LU per step | 6.405 | 6.786 |
| sparse LU pre-factor | 0.804 | 1.109 |
| banded Thomas | 3.397 | 4.768 |

Max abs difference sparse vs dense and banded vs dense ~ roundoff (see raw JSON).

## 4. Boris particle push AoS vs SoA (20,000 particles x 50 steps, B z 1 T)

- scalar Python list AoS: p50 670.4 ms (p95 679.9)
- numpy SoA vectorized: p50 10.5 ms (p95 13.7), speedup ~63.6x
- max abs difference position/velocity ~0 (same algorithm, roundoff).

## 5. Adaptive FEM vs uniform at same error (E13 synthetic fixture, Python)

- Adaptive: 90 cells, error 1.19e-3*peak, p50 170 ms (p95 173 ms)
- Uniform 96: error 2.36e-3*peak, p50 189 ms; Uniform 128: 1.35e-3, p50 250 ms; Uniform 192:
  0.586e-3, p50 374 ms.
Error-matched comparison in experiment uses minimal uniform achieving <= adaptive error = 192 cells;
adaptive cell ratio 90/192 = 0.469 <= 0.5 (E13d PASS). Python timing is single-threaded and dominated
by interpreter/linalg overhead; not extrapolated to C++/GPU.

## 6. Scaling / worst case / memory

- Memory peak (MB, tracemalloc) per benchmark appended in raw/benchmarks.json; dense N=512 Poisson ~ a
  few MB, sparse much smaller.
- Worst cases: ill-conditioned 1D layered conductivity contrast 5.8e7 vs 1e-2 (double dense solve
  forward error ~3e-6; high-precision Decimal/Thomas used for golden checks); non-converged fixed GS
  sweeps; non-smooth/unsupported B-H (rejected).
- Cost model: graph step O(N_nodes) banded/sparse; field patch O(N_cells) implicit; particle O(Np)
  vectorized; adaptive cost = active cells; GPU design (not measured) see GPU_ARCHITECTURE.md.
