#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""Generate ../SOURCE-MAP.json: 44 runes (from RD-1 inventory) + per-channel
producer->consumer trace + environment param reading audit. Read-only over the
worktree; stdlib only. Reproduce: python gen_sourcemap.py
All file:line refer to baseline 2c3a6fe7 (RD-1 HEAD), tree 9eb8f2b3.
"""
import json
import os

HERE = os.path.dirname(os.path.abspath(__file__))
PKG = os.path.normpath(os.path.join(HERE, ".."))
RD1_INV = os.path.normpath(os.path.join(HERE, "..", "..",
                                      "TERRALAB-RUNE-EMERGENCE-RD-1", "RUNE-INVENTORY.json"))
BASELINE = "2c3a6fe7e667dfa88deefd43e71a166599a671a8"
TREE = "9eb8f2b39c8643dee15527f7d12e635d8849483c"

# Channel trace: producer -> package -> real consumer(s). file:line at baseline.
# classification: IMPLEMENTED (active physical consumer), SOURCE_ONLY (presentation/
# test/legacy-only or accumulation), ISLAND (CANON 13), REFERENCE_ONLY, BLOCKED, UNSUPPORTED.
CHANNELS = [
    {"channel": "Temperature", "units": "K (absolute)", "default": 293.15, "clamp": ">=0 field; [0,3000] on apply",
     "producers": "Fehu/Isa/Sowilo/etc solo (RuneEffects.cpp); pairs (RuneMatrix.cpp)",
     "in_package": "TemperatureDelta = (T-293.15)*factor*MagicWeight/EffectiveHeatCapacity (RuneEffectSolver.cpp:150-160)",
     "consumers": ["ApplyCast heat via enthalpy AddHeatEnergy(m*(H1-H0),m) + MagicInjectionJBySource[Cast] (RunePhysicsComponent.cpp:171-208)",
                    "StepPassive relaxation tau=10s + heat/cold DoT (RunePhysicsComponent.cpp:580-600)",
                    "ThermalPropagationSubsystem contact exchange (ComputeHeatExchange RuneEffectSolver.cpp:201)"],
     "spatial_temporal": "point scalar per cast; spatial via contact graph; time via relaxation tau",
     "classification": "IMPLEMENTED"},
    {"channel": "ThermalShock", "units": "gameplay (K-range * brittleness)", "default": 0, "clamp": "none",
     "producers": "ApplyChainInternal phase 4: (peak-trough)*brittleness*mult, requested by Fehu-Isa adjacency (RuneMatrix.cpp:30-72)",
     "in_package": "ThermalShock*factor; bFractured = shock>threshold (RuneEffectSolver.cpp:180-195)",
     "consumers": ["ApplyThermalShock: Health damage or FractureGC/SliceRouter fracture (RunePhysicsComponent.cpp:274-310)"],
     "spatial_temporal": "path functional (peak-trough over chain), not final delta; point aggregate",
     "classification": "IMPLEMENTED"},
    {"channel": "Charge", "units": "gameplay charge", "default": 0, "clamp": "none field; +/-1000 on apply",
     "producers": "Spark/TheOne solo (RuneEffects.cpp); ChargeDelta package",
     "in_package": "ChargeDelta = (Q-0)*factor*MagicWeight (RuneEffectSolver.cpp:162)",
     "consumers": ["StoredCharge clamp +/-1000 (RunePhysicsComponent.cpp:210-214)",
                    "StepPassive lightning discharge to nearest conductor + ArcHeat (RunePhysicsComponent.cpp:530-575)",
                    "ComputeChargeOutflow contact tau=1s (SINK) + passive tau=5s (RuneEffectSolver.cpp:213-228)",
                    "ApplyLorentzForce reads StoredCharge (RunePhysicsComponent.cpp:505), but MagneticField=0 so impulse is zero"],
     "spatial_temporal": "point scalar; spatial via contact discharge; time via decay taus. NOTE: EMNetworkSubsystem is a SEPARATE charge system on UMaterialStateComponent nodes; it never reads/writes FFieldState.Charge",
     "classification": "IMPLEMENTED"},
    {"channel": "Velocity", "units": "gameplay -> m/s at package", "default": "(0,0,0)", "clamp": "none field; cap 30 m/s package",
     "producers": "Raidho/Hagalaz/Tiwaz/Laguz/Antagonia/Claw/TheOne solo (velocity-feedback along current dir); pairs Vx",
     "in_package": "VelocityDelta oriented by cast basis, *factor, cap 30 m/s (RuneEffectSolver.cpp:120-135)",
     "consumers": ["ApplyKinetics: Character LaunchCharacter / simulating prim AddImpulse(dv*100,velChange) / static bUnsupportedKinetics (RunePhysicsComponent.cpp:382-409)"],
     "spatial_temporal": "vector aggregate per cast; direction feedback within chain; no spatial propagation",
     "classification": "IMPLEMENTED"},
    {"channel": "Wind", "units": "uu/s", "default": "(0,0,0)", "clamp": "none",
     "producers": "URuneWindSubsystem.StepWindPhysics -> SetSimWind -> StellarField.Wind (RuneWindSubsystem.cpp:166; RunePhysicsComponent.cpp:1353-1355); NO rune writes Wind",
     "in_package": "NOT a package channel",
     "consumers": ["CHANNEL is write-only: only reader anywhere is test SimLodRichnessTests.cpp:315 (GetStellarField().Wind); NO production read of the channel",
                    "real wind physics BYPASSES the channel: URuneWindSubsystem.GetWindAtPosition -> drag (RuneWindSubsystem.cpp:106-123), FAR downwind drift (RunePhysicsComponent.cpp:1388-1404), contact thermal advection (RunePhysicsWorldSubsystem.cpp:421-438), fire-spread assist (RuneWindSubsystem.cpp:178-219)"],
     "spatial_temporal": "CHANNEL = write-only per-body snapshot (SOURCE_ONLY); the SUBSYSTEM is a genuine spatial field (position-dependent, zone coefficients, thermal breeze) living outside the channel",
     "classification": "SOURCE_ONLY"},
    {"channel": "MagneticField", "units": "Tesla", "default": "(0,0,0)", "clamp": "none",
     "producers": "NOT written in production (CANON 13 island); written only by tests",
     "in_package": "NOT a package channel",
     "consumers": ["ApplyLorentzForce reads StellarField.MagneticField (RunePhysicsComponent.cpp:505) — but field not fed in production"],
     "spatial_temporal": "would be spatial; currently island",
     "classification": "ISLAND"},
    {"channel": "ElectricPotential", "units": "Volt", "default": 0, "clamp": "+/-1000 (EMTuning.h:7)",
     "producers": "EMNetworkSubsystem SolveNetwork (gate-verified em-gates EM1/2/3); NOT read into production FieldState",
     "in_package": "NOT a package channel",
     "consumers": ["RuneCastEnergyCostJ prices dQ*V with Current.ElectricPotential (RunePhysicsTypes.h:346-347), BUT production callers use 2-arg RuneCastEnergyCost with DEFAULT FFieldState (ElectricPotential=0 -> 1V floor always applies, Types.h:264/368); live-value calls are tests only",
                    "EMNetworkSubsystem potentials live in NodePotential maps (EMNetworkSubsystem.cpp:440-445), never in FFieldState (CANON 13:483/884/1143)"],
     "spatial_temporal": "network node potential; island wrt rune field; no live production consumer",
     "classification": "ISLAND"},
    {"channel": "Gravity", "units": "m/s^2", "default": "(0,0,-9.81)", "clamp": "none field; cap 30 m/s^2 package",
     "producers": "Gebo/TheOne solo Gravity.Z -= 5*M (DOWN only, RuneEffects.cpp ApplyGebo); pairs Gz",
     "in_package": "GravityDelta = (G-G0)*factor, cap 30 m/s^2 (RuneEffectSolver.cpp:137-145)",
     "consumers": ["ApplyGravityStatus: RuneFieldChaos uniform field controller 3s, per-step m*dg*dt; Character bUnsupportedGravity (RunePhysicsComponent.cpp:411-450)"],
     "spatial_temporal": "vector; uniform conservative field (distance-independent); status duration 3s; DOWN only (no levitation)",
     "classification": "IMPLEMENTED"},
    {"channel": "LightFlux", "units": "gameplay light", "default": 0, "clamp": "none",
     "producers": "Fehu/Wunjo/Sowilo/TheOne solo; pairs (RuneEffects.cpp/RuneMatrix.cpp)",
     "in_package": "NOT a package channel",
     "consumers": ["UI presentation RuneTestWidget.cpp:455", "legacy CastDispatcher.cpp:21 field delta",
                    "stellar light accumulation RunePhysicsComponent.cpp:777 (Star 500*dt)"],
     "spatial_temporal": "point scalar; presentation/stellar; no physical body consumer in 3B package",
     "classification": "SOURCE_ONLY"},
    {"channel": "Entropy", "units": "normalized 0..1", "default": 0.5, "clamp": "[0,1]",
     "producers": "Hagalaz/Entropia/Chaos/Antagonia (+); Synthesis/Cosmos/Wunjo (-); Balance relax",
     "in_package": "ChaosIntensity = max(0, Entropy-0.5)*factor (positive-part, RuneEffectSolver.cpp:173)",
     "consumers": ["ApplyChaos: VRand impulse min(intensity*20,30) + damage intensity*50 (RunePhysicsComponent.cpp:336-357)"],
     "spatial_temporal": "point scalar; negative part discarded (Order runes package-degenerate)",
     "classification": "IMPLEMENTED"},
    {"channel": "LifeForce", "units": "normalized 0..1", "default": 0.5, "clamp": "[0,1]",
     "producers": "Uruz/Anima/Zoe (+); Balance relax to 0.5; pairs",
     "in_package": "HealAmount = max(0, LifeForce-0.5)*100 (NOT attenuated by resistance, RuneEffectSolver.cpp:167)",
     "consumers": ["ApplyHeal (RunePhysicsComponent.cpp:312-320)", "ApplyNature regen 10HP/s 5s (RunePhysicsComponent.cpp:374-380)"],
     "spatial_temporal": "point scalar; living targets only (HealthComponent)",
     "classification": "IMPLEMENTED"},
    {"channel": "DeathForce", "units": "normalized 0..1", "default": 0.5, "clamp": "[0,1]",
     "producers": "Thanatos/Anaerobic (+); Balance relax",
     "in_package": "DeathDamage = max(0, DeathForce-0.5)*100*factor (RuneEffectSolver.cpp:169)",
     "consumers": ["ApplyDeath necrosis (RunePhysicsComponent.cpp:316)", "Blood lifesteal 0.5*DeathDamage to caster (RunePhysicsComponent.cpp:228-239)"],
     "spatial_temporal": "point scalar; living targets; transfer enemy->caster (external source)",
     "classification": "IMPLEMENTED"},
    {"channel": "Void", "units": "field 0..1000", "default": 0, "clamp": "[0,1000]",
     "producers": "Wyrd solo +0.3*M (RuneEffects.cpp ApplyWyrd)",
     "in_package": "NOT a package channel",
     "consumers": ["NO physical consumer of FFieldState.Void (accumulation only); caster Void-PRICE is separate UResonanceComponent.VoidEnergy (ResonanceComponent.h:318-324, TrySpend/Recover)",
                    "stellar instance StellarField.Void has feedback accumulation (Protostar/Star/BlackHole, RunePhysicsComponent.cpp:820-828) and feeds stellar entropy at Void>=8 — stellar island, not a body physical channel"],
     "spatial_temporal": "point accumulation; field Void != caster VoidEnergy; stellar feedback is island; no physical body effect",
     "classification": "SOURCE_ONLY"},
    {"channel": "TimeRate", "units": "multiplier", "default": 1.0, "clamp": "NOT clamped in field Clamp(); [0,2] on apply (TimeRateClamp)",
     "producers": "Chronos/Jera/Dagaz/Scale (+); Kairos (-); Akasha (+0.3)",
     "in_package": "TimeRateDelta = (TimeRate-1)*factor (signed, RuneEffectSolver.cpp:175)",
     "consumers": ["ApplyTime CustomTimeDilation=clamp(1+delta,0,2) (RunePhysicsComponent.cpp:363)",
                    "BlackHole CustomTimeDilation=StellarField.TimeRate (RunePhysicsComponent.cpp:830)",
                    "TimeRatePairClock=min(clampA,clampB) consumed by ThermalPropagationSubsystem.cpp:529, MaterialContactReactions.cpp:151, RuneCatalogRadiation.cpp:101, StTerrainLakeContact.cpp:21, RunePhysicsWorldSubsystem.cpp:411/482",
                    "true zero honored (stellar-gates TimeStopAtHorizon pass run-20261123-002635)"],
     "spatial_temporal": "REAL time semantics: per-actor dilation + pair-clock freezes exchange at 0",
     "classification": "IMPLEMENTED"},
    {"channel": "Resistance", "units": "normalized 0..1", "default": 0, "clamp": "[0,1] field; <=0.8 apply",
     "producers": "Nauthiz/Algiz/Scale (+); pairs Res",
     "in_package": "ResistanceGain=clamp(max(0,Res),0,0.8); factor=1-clamp(ResistanceSnapshot,0,0.8) attenuates all EXCEPT heal (RuneEffectSolver.cpp:90-100)",
     "consumers": ["ActiveResistance status 5s, applies to SUBSEQUENT casts (snapshot before cast) (RunePhysicsComponent.cpp:216-223)"],
     "spatial_temporal": "point scalar; status duration 5s; snapshot-before-cast semantics",
     "classification": "IMPLEMENTED"},
    {"channel": "Memory", "units": "normalized 0..1", "default": 0, "clamp": "[0,1]",
     "producers": "Mannaz/Othala/Akasha/Eye (+); Perthro stochastic; Ansuz pairs",
     "in_package": "MemoryDelta = max(0, Memory)*factor (positive-part, RuneEffectSolver.cpp:177)",
     "consumers": ["ApplyMemory: EchoTemperatureK=T snapshot, MemoryEchoLevel+=delta (RunePhysicsComponent.cpp:364-372)",
                    "replay consumed ONLY by test PlayRoomSchool4Tests.cpp SchoolMemoryEcho — NO production replay"],
     "spatial_temporal": "point scalar; record-only; replay UNSUPPORTED",
     "classification": "SOURCE_ONLY"},
    {"channel": "SpaceDistortion", "units": "normalized 0..1 -> cm", "default": 0, "clamp": "[0,1]",
     "producers": "Aether/Ehwaz (+); Chaos (+)",
     "in_package": "SpaceBlinkDistanceCm = max(0, SpaceDistortion)*1000*factor (RuneEffectSolver.cpp:171)",
     "consumers": ["ApplySpace: sweep SetActorLocation along cast dir (RunePhysicsComponent.cpp:325-334)"],
     "spatial_temporal": "point scalar -> spatial teleport (sweep); cap 10m; no persistent spatial field",
     "classification": "IMPLEMENTED"},
]

# Environment params: actually read in production vs contract-only.
# Verified at baseline 2c3a6fe7 (RD-2 consumer trace + direct source check).
ENV_PARAMS = [
    {"param": "Material", "status": "ACTIVE", "where": "GetHeatCapacity/GetConductivity -> EnvNorm::ReferenceFor (FieldState.h:200-213); ApplyMaterialDefaults fracture (259-268); FromMaterial (RunePhysicsTypes.cpp:30-52)"},
    {"param": "Humidity", "status": "ACTIVE for heat capacity ONLY", "where": "EffectiveHeatCapacity=HC*(1+humidity), applied ONCE (RuneEffectSolver.cpp:157-161, F2a); SetHumidity (RunePhysicsComponent.cpp:901). NOTE: stale header claim 'increases conductivity too' (FieldState.h:220-223) NOT realized — GetEffectiveConductivity is dry (RunePhysicsTypes.cpp:64-67); conductivity part CONTRACT-ONLY"},
    {"param": "HeatCapacityOverride", "status": "ACTIVE", "where": "GetHeatCapacity (FieldState.h:205); written by ToEnvironmentState (RunePhysicsTypes.cpp:80); BuildEffectPackage reads it"},
    {"param": "ConductivityOverride", "status": "ACTIVE (round trip only)", "where": "GetConductivity (FieldState.h:211) via FromMaterial (RunePhysicsTypes.cpp:42); Solver does NOT read conductivity; contact exchange uses Profile.GetEffectiveConductivity (RunePhysicsWorldSubsystem.cpp:415)"},
    {"param": "MaterialBrittleness", "status": "ACTIVE", "where": "ThermalShock=(peak-trough)*brittleness (RuneMatrix.cpp:62); EffectiveImpactThreshold (RunePhysicsComponent.cpp:987)"},
    {"param": "FractureThreshold", "status": "ACTIVE", "where": "bFractured = shock>threshold (RuneEffectSolver.cpp:179); ApplyFractureStress (RunePhysicsComponent.cpp:269,988)"},
    {"param": "MagicBackground", "status": "CONTRACT-ONLY in production cast path", "where": "mechanism implemented: MagicBackgroundWeight=1/(1-0.5*MB) on Heat/Charge (RuneEffectSolver.cpp:93,151; RunePhysicsTypes.h:233-237). BUT ToEnvironmentState NEVER sets MagicBackground (RunePhysicsTypes.cpp:70-85) and FRunePhysicsProfile has no such field -> production ApplyCast always passes MB=0; non-zero writes are tests only (RuneMagicBackgroundTest.cpp:178). CT-06 contrast reachable in tests/fixtures, not normal production casts"},
    {"param": "DensityKgPerM3 (FEnvironmentState)", "status": "CONTRACT-ONLY", "where": "written by ToEnvironmentState (RunePhysicsTypes.cpp:81) to preserve SI across seam; read ONLY by Data/RuneDataParityTests.cpp:463. NOTE: mass derivation uses MaterialProfile.Density_kgm3 (a different field), not this env param"},
    {"param": "SpecificHeatJPerKgK (FEnvironmentState)", "status": "CONTRACT-ONLY", "where": "written ToEnvironmentState (RunePhysicsTypes.cpp:82); read ONLY RuneDataParityTests.cpp:464. EnvNorm heat capacity uses hardcoded SI reference constants, not this field"},
    {"param": "ConductivityWPerMK (FEnvironmentState)", "status": "CONTRACT-ONLY", "where": "written ToEnvironmentState (RunePhysicsTypes.cpp:83); read ONLY RuneDataParityTests.cpp:465"},
    {"param": "SI calibration fields (FractureEnergyJ/FrictionCoefficient/RestitutionCoefficient)", "status": "partial", "where": "declared in FRunePhysicsProfile (RunePhysicsTypes.h:475-495); friction/restitution used by Chaos contact, FractureEnergyJ report-only (FRuneFractureSnapshot) — NOT all consumed by rune package"},
]


def main():
    inv = json.load(open(RD1_INV, encoding="utf-8"))
    runes = inv["runes"]
    assert len(runes) == 44, "expected 44 runes from RD-1 inventory"
    # augment each rune with package-entry + consumer classification summary
    for r in runes:
        rid = r["id"]
        r["package_entry"] = "URuneEffectSolver::BuildEffectPackage (RuneEffectSolver.cpp:73) -> URunePhysicsComponent::ApplyCast (RunePhysicsComponent.cpp:124)"
        r["legacy_path"] = "live legacy = URuneMatrix::CastChainAtActorDetailed fallback (RuneMatrix.cpp:123-197): material from name string, ThermalShock damage/hide + LifeForce heal only; no package. Casting/CastDispatcher.cpp DispatchCast is DEAD (0 callers)"
        r["channel_trace_ref"] = "see channels[] for per-channel consumers"
    out = {
        "package": "TERRALAB-FIELD-MATTER-COUPLING-RD-2",
        "baseline_commit": BASELINE,
        "baseline_tree": TREE,
        "parent_commit": "b2f8c86889e02de101a673810c7593bc092ac0cb",
        "rune_count": len(runes),
        "runes": runes,
        "channels": CHANNELS,
        "channel_count": len(CHANNELS),
        "environment_params": ENV_PARAMS,
        "legacy_vs_3b": {
            "dispatch": "URuneMatrix::CastChainAtActorDetailed (RuneMatrix.cpp:95-204): target with URunePhysicsComponent -> 3B ApplyCast (117-119, bLegacyPath=false); else bLegacyPath=true (123) legacy fallback",
            "legacy_3a_live": "RuneMatrix.cpp:123-197 fallback: material inferred from mesh material NAME string (127-135), ApplyMaterialDefaults (136), ApplyChain from default Initial (141-142), ShouldFracture (146); consumes ONLY ThermalShock -> Health damage (150-155) or hide+voxel debris (159-176) and LifeForce positive gain -> heal x100 (184-197). No resistance/heat-capacity/enthalpy/velocity/gravity/charge/status channels; voxel fallback only (no GC source-mesh)",
            "legacy_dispatch_dead": "Casting/CastDispatcher.cpp DispatchCast (6-33) has ZERO callers (only definition + CastDispatcher.h:12 declaration; plain free function, not UFUNCTION) — dead/SOURCE_ONLY code, NOT a live path; FReplayProtection::RegisterCast likewise only here + CastTests.cpp:101-102",
            "3b": "RunePhysicsComponent.cpp:124 ApplyCast: WmsWriteScope admission -> MarkCastTarget -> BuildEffectPackage -> ordered channel application + enthalpy ledger",
        },
        "classification_legend": {
            "IMPLEMENTED": "active physical consumer in production",
            "SOURCE_ONLY": "code exists but consumer is presentation/test/legacy-only or accumulation (no active physical body effect)",
            "REFERENCE_ONLY": "SPF reference, no runtime link",
            "ISLAND": "CANON 13: not wired into production (MagneticField not written / ElectricPotential not read)",
            "BLOCKED": "depends on blocked subsystem",
            "UNSUPPORTED": "no consumer / not implemented",
        },
        "note": "file:line at baseline 2c3a6fe7. Scalar channels are NOT attributed spatial/temporal semantics without evidence (see spatial_temporal per channel). Void field != caster VoidEnergy. Balance regulates normalized channels, NOT temperature.",
    }
    path = os.path.join(PKG, "SOURCE-MAP.json")
    with open(path, "w", encoding="utf-8") as f:
        json.dump(out, f, indent=2, ensure_ascii=False)
    print("SOURCE-MAP.json: %d runes, %d channels, %d env params" % (len(runes), len(CHANNELS), len(ENV_PARAMS)))


if __name__ == "__main__":
    main()
