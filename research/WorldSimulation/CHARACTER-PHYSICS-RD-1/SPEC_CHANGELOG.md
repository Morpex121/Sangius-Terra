# SPEC_CHANGELOG — CHARACTER-PHYSICS-RD-1

Frozen spec base: `db0dfe73bd4941b1a204ca8114d63bc30bee92a8` (`SPEC.json` version
`1.0.0-frozen`, sha256 `72405e83d94f62279c04770dc1044450c2dc6c1cc9440b92b818add34c40ad14`).

## 1. Pre-implementation arithmetic correction (before any experiment code was run)

- Date ordering: this entry was committed **before** the model/experiment code was created and
  before the first run; no measured result existed when the threshold was changed.
- Location: `S10_WALL_RECOVERY` criterion `wall_height_gain_m`.
- Old: `>= 0.8 m`.
- New: `>= 0.2 m`.
- Reason: the frozen model text declares wall-run upward acceleration `a_up = 2.0 m/s^2` for
  `t = 0.5 s` with zero initial vertical velocity, so the exact kinematic height gain is
  `0.5 * a_up * t^2 = 0.25 m`; the old threshold `0.8 m` was arithmetically inconsistent with
  the declared model. No other parameter or criterion changed.
- New SPEC sha256: `b7358672564fef3aa35bc41a8c4a5096c891b0195c788c6c3d993cfb2ef0f83f`
  (file sha256 at commit time; also recorded in `manifest.json`).

## 2. No other changes

All other criteria remain as frozen in `db0dfe73`. Future changes require an explicit entry here
and a new commit; criteria are never edited to fit results.
