"""Frozen experiment constants (SPEC v1). No game-number tuning."""
from __future__ import annotations

G_STD = 9.81
RHO0 = 1000.0
B_TAIT = 2000.0
GAMMA_TAIT = 7.0
MU_WATER = 0.018
# Existing WaterSphCore defaults (cm units inside the mirror)
SPH_G_CM = 980.0
SPH_GRAIN_RADIUS_CM = 2.0
SPH_FIXED_DT_S = 1.0 / 60.0
SPH_RESTITUTION = 0.2
SPH_WAKE_IMPACT_CM_S = 100.0
SPH_MICRO_SPEED_CM_S = 1.0
SPH_ACTIVE_CAP_LOCAL = 512
SPH_ACTIVE_CAP_GLOBAL = 4096
SPH_SLEEP_FRAMES = 30
SPH_SLEEP_COOLDOWN = 60
SPH_LATENT_FUSION = 350016.0

# Adaptive activation thresholds (frozen before experiments; existing wake thresholds)
ACT_BODY_SPEED_CM_S = 50.0
ACT_IMPACT_SPEED_CM_S = 100.0
ACT_FIELD_ENERGY_J = 1000.0
ACT_E_HI_J = 1.0e-3
ACT_E_LO_J = 1.0e-5
ACT_GRAD_HI = 0.05       # depth gradient |dh/dx| dimensionless
ACT_GRAD_LO = 0.01
ACT_HOLD_FRAMES = 5
ACT_COOLDOWN_FRAMES = 10
REST_SPEED_CM_S = 1.0

# Molar mass of steam: synthetic explicit scope for gas model (kg/mol)
H2O_MOLAR_MASS = 0.018015
R_GAS = 8.314462618
