"""Shallow-water candidate (1-D and 2-D finite volume, HLL, SSP-RK2)."""
from __future__ import annotations

import math
from dataclasses import dataclass, field
from typing import Optional, Tuple

import numpy as np

from .config import G_STD


def _hll_flux_1d(hL, uL, hR, uR, g):
    """Return (Fh, Fq) arrays for 1-D SWE using Davis wave speeds."""
    hL = np.maximum(hL, 0.0); hR = np.maximum(hR, 0.0)
    cL = np.sqrt(g * hL); cR = np.sqrt(g * hR)
    qL = hL * uL; qR = hR * uR
    FLh = qL
    FLq = qL * uL + 0.5 * g * hL * hL
    FRh = qR
    FRq = qR * uR + 0.5 * g * hR * hR
    dryL = hL <= 1e-14
    dryR = hR <= 1e-14
    sL = np.where(dryL, uR - 2.0 * cR,
                  np.where(dryR, uL - cL, np.minimum(uL - cL, uR - cR)))
    sR = np.where(dryR, uL + 2.0 * cL,
                  np.where(dryL, uR + cR, np.maximum(uL + cL, uR + cR)))
    sL = np.where(dryL & dryR, 0.0, sL)
    sR = np.where(dryL & dryR, 0.0, sR)
    denom = np.where(np.abs(sR - sL) > 1e-14, sR - sL, 1.0)
    Fh = np.where(sL >= 0, FLh,
                  np.where(sR <= 0, FRh,
                           (sR * FLh - sL * FRh + sL * sR * (hR - hL)) / denom))
    Fq = np.where(sL >= 0, FLq,
                  np.where(sR <= 0, FRq,
                           (sR * FLq - sL * FRq + sL * sR * (qR - qL)) / denom))
    both_dry = (hL <= 0) & (hR <= 0)
    Fh = np.where(both_dry, 0.0, Fh)
    Fq = np.where(both_dry, 0.0, Fq)
    return Fh, Fq


@dataclass
class SweResult:
    steps: int
    mass0: float
    mass1: float
    mom0: float
    mom1: float
    energy0: float
    energy1: float
    min_h_raw: float
    clamped_cells: int
    dt_retries: int


class ShallowWater1D:
    def __init__(self, nx: int, length: float, g: float = G_STD,
                 wall_left: bool = True, wall_right: bool = True):
        self.nx = nx
        self.length = length
        self.dx = length / nx
        self.g = g
        self.wall_left = wall_left
        self.wall_right = wall_right
        self.blocked = np.zeros(nx, dtype=bool)
        self.h = np.zeros(nx)
        self.q = np.zeros(nx)
        self.x = (np.arange(nx) + 0.5) * self.dx
        self.t = 0.0
        self.dt_retries = 0
        self.min_h_raw = 0.0
        self.clamped_cells = 0
        self.steps = 0
        self.ledger: list[dict] = []

    def mass(self) -> float:
        return float(np.sum(self.h) * self.dx)

    def momentum(self) -> float:
        return float(np.sum(self.q) * self.dx)

    def energy(self) -> float:
        h = self.h
        u = np.where(h > 1e-14, self.q / np.maximum(h, 1e-300), 0.0)
        return float(np.sum((0.5 * h * u * u + 0.5 * self.g * h * h) * self.dx))

    @staticmethod
    def _minmod(a, b):
        return np.where(a * b > 0.0, np.where(np.abs(a) < np.abs(b), a, b), 0.0)

    def _rhs(self, U: np.ndarray) -> np.ndarray:
        h = np.maximum(U[0], 0.0)
        q = U[1]
        h = np.where(self.blocked, 0.0, h)
        q = np.where(self.blocked, 0.0, q)
        u = np.where(h > 1e-14, q / np.maximum(h, 1e-300), 0.0)
        n = self.nx
        # MUSCL minmod reconstruction in conserved variables (2nd order)
        sh = np.zeros(n); sq = np.zeros(n)
        if n > 2:
            sh[1:-1] = self._minmod(h[2:] - h[1:-1], h[1:-1] - h[:-2])
            sq[1:-1] = self._minmod(q[2:] - q[1:-1], q[1:-1] - q[:-2])
        hl = h[:-1] + 0.5 * sh[:-1]
        hr = h[1:] - 0.5 * sh[1:]
        ql = q[:-1] + 0.5 * sq[:-1]
        qr = q[1:] - 0.5 * sq[1:]
        # positivity fallback to first order for any face with negative depth
        bad = (hl < 0.0) | (hr < 0.0)
        hl = np.where(bad, h[:-1], hl); hr = np.where(bad, h[1:], hr)
        ql = np.where(bad, q[:-1], ql); qr = np.where(bad, q[1:], qr)
        ul = np.where(hl > 1e-14, ql / np.maximum(hl, 1e-300), 0.0)
        ur = np.where(hr > 1e-14, qr / np.maximum(hr, 1e-300), 0.0)
        Fh = np.zeros(n + 1)
        Fq = np.zeros(n + 1)
        fh, fq = _hll_flux_1d(hl, ul, hr, ur, self.g)
        bl = self.blocked[:-1]; br = self.blocked[1:]
        wall_l = bl & ~br
        wall_r = br & ~bl
        # wall face adjacent to fluid: mass 0, pressure flux 0.5 g h_fluid^2
        fh = np.where(bl | br, 0.0, fh)
        fq = np.where(wall_l, 0.5 * self.g * h[1:] * h[1:], fq)
        fq = np.where(wall_r, 0.5 * self.g * h[:-1] * h[:-1], fq)
        Fh[1:n] = fh
        Fq[1:n] = fq
        # outer boundaries
        if self.wall_left:
            Fh[0] = 0.0
            Fq[0] = 0.5 * self.g * h[0] * h[0]
        else:
            Fh[0] = q[0]
            Fq[0] = q[0] * u[0] + 0.5 * self.g * h[0] * h[0]
        if self.wall_right:
            Fh[n] = 0.0
            Fq[n] = 0.5 * self.g * h[-1] * h[-1]
        else:
            Fh[n] = q[-1]
            Fq[n] = q[-1] * u[-1] + 0.5 * self.g * h[-1] * h[-1]
        dh = -(Fh[1:] - Fh[:-1]) / self.dx
        dq = -(Fq[1:] - Fq[:-1]) / self.dx
        dh = np.where(self.blocked, 0.0, dh)
        dq = np.where(self.blocked, 0.0, dq)
        return np.vstack([dh, dq])

    def _cfl_dt(self, U: np.ndarray, cfl: float) -> float:
        h = np.maximum(U[0], 0.0)
        fluid = ~self.blocked
        if not np.any(fluid) or np.max(h) <= 0:
            return 0.05
        u = np.where(h > 1e-14, U[1] / np.maximum(h, 1e-300), 0.0)
        a = np.where(fluid, np.abs(u) + np.sqrt(self.g * h), 0.0)
        amax = float(np.max(a))
        if amax <= 0:
            return 0.05
        return cfl * self.dx / amax

    def step(self, dt_target: float, cfl: float = 0.4, max_retries: int = 12) -> float:
        """Advance up to dt_target using CFL substeps; SSP-RK2; positivity retry."""
        remaining = dt_target
        while remaining > 1e-15:
            U0 = np.vstack([self.h, self.q])
            dt = min(remaining, self._cfl_dt(U0, cfl))
            if dt <= 0:
                break
            retries = 0
            while True:
                U1 = U0 + dt * self._rhs(U0)
                U2 = 0.5 * U0 + 0.5 * (U1 + dt * self._rhs(U1))
                h2 = U2[0].copy()
                min_h = float(np.min(h2[~self.blocked])) if np.any(~self.blocked) else 0.0
                if min_h < -1e-13 and retries < max_retries:
                    dt *= 0.5
                    retries += 1
                    self.dt_retries += 1
                    continue
                # only tiny round-off (<1e-13) is floored; recorded
                self.min_h_raw = min(self.min_h_raw, min_h)
                if min_h < 0:
                    n_neg = int(np.sum(h2 < 0))
                    self.clamped_cells += n_neg
                    h2 = np.maximum(h2, 0.0)
                break
            self.h = np.where(self.blocked, 0.0, h2)
            self.q = np.where(self.blocked, 0.0, U2[1])
            self.t += dt
            self.steps += 1
            remaining -= dt
        return dt_target - remaining

    def set_dam_break(self, dam_x: float, h_left: float, h_right: float = 0.0):
        self.h = np.where(self.x < dam_x, h_left, h_right)
        self.q = np.zeros_like(self.h)

    def snapshot_state(self) -> Tuple[np.ndarray, np.ndarray]:
        return self.h.copy(), self.q.copy()


class ShallowWater2D:
    def __init__(self, nx: int, ny: int, dx: float, dy: float, g: float = G_STD):
        self.nx = nx; self.ny = ny; self.dx = dx; self.dy = dy; self.g = g
        self.h = np.zeros((nx, ny))
        self.qx = np.zeros((nx, ny))
        self.qy = np.zeros((nx, ny))
        self.blocked = np.zeros((nx, ny), dtype=bool)
        self.t = 0.0
        self.steps = 0
        self.dt_retries = 0
        self.min_h_raw = 0.0
        self.clamped_cells = 0
        self.x = (np.arange(nx) + 0.5) * dx
        self.y = (np.arange(ny) + 0.5) * dy

    def mass(self) -> float:
        return float(np.sum(self.h) * self.dx * self.dy)

    def momentum(self) -> Tuple[float, float]:
        return (float(np.sum(self.qx) * self.dx * self.dy),
                float(np.sum(self.qy) * self.dx * self.dy))

    def energy(self) -> float:
        h = self.h
        u = np.where(h > 1e-14, self.qx / np.maximum(h, 1e-300), 0.0)
        v = np.where(h > 1e-14, self.qy / np.maximum(h, 1e-300), 0.0)
        return float(np.sum((0.5 * h * (u * u + v * v) + 0.5 * self.g * h * h) * self.dx * self.dy))

    def _fluxes(self, h, qx, qy):
        h = np.where(self.blocked, 0.0, np.maximum(h, 0.0))
        qx = np.where(self.blocked, 0.0, qx)
        qy = np.where(self.blocked, 0.0, qy)
        u = np.where(h > 1e-14, qx / np.maximum(h, 1e-300), 0.0)
        v = np.where(h > 1e-14, qy / np.maximum(h, 1e-300), 0.0)
        nx, ny = self.nx, self.ny
        # x-faces: shape (nx+1, ny)
        Fxh = np.zeros((nx + 1, ny)); Fxm = np.zeros((nx + 1, ny)); Fxn = np.zeros((nx + 1, ny))
        hl = h[:-1, :]; hr = h[1:, :]
        ul = u[:-1, :]; ur = u[1:, :]
        vl = v[:-1, :]; vr = v[1:, :]
        # HLL x
        cl = np.sqrt(self.g * hl); cr = np.sqrt(self.g * hr)
        dryL = hl <= 1e-14; dryR = hr <= 1e-14
        sL = np.where(dryL, ur - 2.0 * cr, np.where(dryR, ul - cl, np.minimum(ul - cl, ur - cr)))
        sR = np.where(dryR, ul + 2.0 * cl, np.where(dryL, ur + cr, np.maximum(ul + cl, ur + cr)))
        sL = np.where(dryL & dryR, 0.0, sL); sR = np.where(dryL & dryR, 0.0, sR)
        den = np.where(np.abs(sR - sL) > 1e-14, sR - sL, 1.0)
        FLh = hl * ul; FRh = hr * ur
        FLm = hl * ul * ul + 0.5 * self.g * hl * hl
        FRm = hr * ur * ur + 0.5 * self.g * hr * hr
        FLn = hl * ul * vl; FRn = hr * ur * vr
        fh = np.where(sL >= 0, FLh, np.where(sR <= 0, FRh,
             (sR * FLh - sL * FRh + sL * sR * (hr - hl)) / den))
        fm = np.where(sL >= 0, FLm, np.where(sR <= 0, FRm,
             (sR * FLm - sL * FRm + sL * sR * (hr * ur - hl * ul)) / den))
        fn = np.where(sL >= 0, FLn, np.where(sR <= 0, FRn,
             (sR * FLn - sL * FRn + sL * sR * (hr * vr - hl * vl)) / den))
        both_dry = (hl <= 0) & (hr <= 0)
        fh = np.where(both_dry, 0.0, fh); fm = np.where(both_dry, 0.0, fm); fn = np.where(both_dry, 0.0, fn)
        bl = self.blocked[:-1, :]; br = self.blocked[1:, :]
        wall_l = bl & ~br; wall_r = br & ~bl
        fh = np.where(bl | br, 0.0, fh)
        fm = np.where(wall_l, 0.5 * self.g * hr * hr, fm)
        fm = np.where(wall_r, 0.5 * self.g * hl * hl, fm)
        fn = np.where(bl | br, 0.0, fn)
        Fxh[1:nx, :] = fh; Fxm[1:nx, :] = fm; Fxn[1:nx, :] = fn
        # left/right outer walls
        Fxm[0, :] = 0.5 * self.g * h[0, :] ** 2
        Fxm[nx, :] = 0.5 * self.g * h[-1, :] ** 2
        # y-faces: shape (nx, ny+1)
        Fyh = np.zeros((nx, ny + 1)); Fym = np.zeros((nx, ny + 1)); Fyn = np.zeros((nx, ny + 1))
        hl = h[:, :-1]; hr = h[:, 1:]
        ul = u[:, :-1]; ur = u[:, 1:]
        vl = v[:, :-1]; vr = v[:, 1:]
        cl = np.sqrt(self.g * hl); cr = np.sqrt(self.g * hr)
        dryL = hl <= 1e-14; dryR = hr <= 1e-14
        sL = np.where(dryL, vr - 2.0 * cr, np.where(dryR, vl - cl, np.minimum(vl - cl, vr - cr)))
        sR = np.where(dryR, vl + 2.0 * cl, np.where(dryL, vr + cr, np.maximum(vl + cl, vr + cr)))
        sL = np.where(dryL & dryR, 0.0, sL); sR = np.where(dryL & dryR, 0.0, sR)
        den = np.where(np.abs(sR - sL) > 1e-14, sR - sL, 1.0)
        FLh = hl * vl; FRh = hr * vr
        FLm = hl * vl * ul; FRm = hr * vr * ur
        FLn = hl * vl * vl + 0.5 * self.g * hl * hl
        FRn = hr * vr * vr + 0.5 * self.g * hr * hr
        fh = np.where(sL >= 0, FLh, np.where(sR <= 0, FRh,
             (sR * FLh - sL * FRh + sL * sR * (hr - hl)) / den))
        fm = np.where(sL >= 0, FLm, np.where(sR <= 0, FRm,
             (sR * FLm - sL * FRm + sL * sR * (hr * ur - hl * ul)) / den))
        fn = np.where(sL >= 0, FLn, np.where(sR <= 0, FRn,
             (sR * FLn - sL * FRn + sL * sR * (hr * vr - hl * vl)) / den))
        both_dry = (hl <= 0) & (hr <= 0)
        fh = np.where(both_dry, 0.0, fh); fm = np.where(both_dry, 0.0, fm); fn = np.where(both_dry, 0.0, fn)
        bl = self.blocked[:, :-1]; br = self.blocked[:, 1:]
        wall_l = bl & ~br; wall_r = br & ~bl
        fh = np.where(bl | br, 0.0, fh)
        fn = np.where(wall_l, 0.5 * self.g * hr * hr, fn)
        fn = np.where(wall_r, 0.5 * self.g * hl * hl, fn)
        fm = np.where(bl | br, 0.0, fm)
        Fyh[:, 1:ny] = fh; Fym[:, 1:ny] = fm; Fyn[:, 1:ny] = fn
        Fyn[:, 0] = 0.5 * self.g * h[:, 0] ** 2
        Fyn[:, ny] = 0.5 * self.g * h[:, -1] ** 2
        return Fxh, Fxm, Fxn, Fyh, Fym, Fyn

    def _rhs(self, U):
        h, qx, qy = U
        Fxh, Fxm, Fxn, Fyh, Fym, Fyn = self._fluxes(h, qx, qy)
        dh = -(Fxh[1:, :] - Fxh[:-1, :]) / self.dx - (Fyh[:, 1:] - Fyh[:, :-1]) / self.dy
        dqx = -(Fxm[1:, :] - Fxm[:-1, :]) / self.dx - (Fym[:, 1:] - Fym[:, :-1]) / self.dy
        dqy = -(Fxn[1:, :] - Fxn[:-1, :]) / self.dx - (Fyn[:, 1:] - Fyn[:, :-1]) / self.dy
        mask = self.blocked
        return (np.where(mask, 0.0, dh), np.where(mask, 0.0, dqx), np.where(mask, 0.0, dqy))

    def _cfl_dt(self, h, qx, qy, cfl):
        h = np.where(self.blocked, 0.0, np.maximum(h, 0.0))
        fluid = ~self.blocked
        if not np.any(fluid) or np.max(h) <= 0:
            return min(self.dx, self.dy) * 0.1
        u = np.where(h > 1e-14, qx / np.maximum(h, 1e-300), 0.0)
        v = np.where(h > 1e-14, qy / np.maximum(h, 1e-300), 0.0)
        c = np.sqrt(self.g * h)
        a = np.where(fluid, np.maximum(np.abs(u) + c, np.abs(v) + c), 0.0)
        amax = float(np.max(a))
        if amax <= 0:
            return min(self.dx, self.dy) * 0.1
        return cfl * min(self.dx, self.dy) / amax

    def step(self, dt_target: float, cfl: float = 0.4, max_retries: int = 12) -> float:
        remaining = dt_target
        while remaining > 1e-15:
            U0 = (self.h.copy(), self.qx.copy(), self.qy.copy())
            dt = min(remaining, self._cfl_dt(*U0, cfl))
            if dt <= 0:
                break
            retries = 0
            while True:
                r1 = self._rhs(U0)
                U1 = tuple(U0[i] + dt * r1[i] for i in range(3))
                r2 = self._rhs(U1)
                U2 = tuple(0.5 * U0[i] + 0.5 * (U1[i] + dt * r2[i]) for i in range(3))
                min_h = float(np.min(U2[0][~self.blocked])) if np.any(~self.blocked) else 0.0
                if min_h < -1e-13 and retries < max_retries:
                    dt *= 0.5; retries += 1; self.dt_retries += 1
                    continue
                self.min_h_raw = min(self.min_h_raw, min_h)
                if min_h < 0:
                    self.clamped_cells += int(np.sum(U2[0] < 0))
                    U2 = (np.maximum(U2[0], 0.0), U2[1], U2[2])
                break
            self.h = np.where(self.blocked, 0.0, U2[0])
            self.qx = np.where(self.blocked, 0.0, U2[1])
            self.qy = np.where(self.blocked, 0.0, U2[2])
            self.t += dt
            self.steps += 1
            remaining -= dt
        return dt_target - remaining
