"""LOG-44 addendum: assign URuneData.Element (school) for all 44 runes.

Verified diagnosis (RuneElemDiag): every rune asset shipped Element=NONE, so the
school token-trace, Knowledge reveal-bonus and Illusion duplicate were unreachable.
Mapping derived from the authoritative field effects in docs/data/runes.csv plus
rune meaning; covers all 17 schools. Owner may retune (data-only, parity test does
not pin Element). Run headless after building GameEditor:
  UnrealEditor-Cmd.exe Game.uproject -run=pythonscript -script=".../assign_rune_schools.py"
  -unattended -nosplash -nullrhi -stdout -FullStdOutLogOutput -log=AssignRuneSchools
"""
import unreal

SCHOOL = {
    'Fehu': 'FIRE', 'Sowilo': 'FIRE', 'Spark': 'FIRE',
    'Isa': 'ICE',
    'Raidho': 'MOTION', 'Claw': 'MOTION',
    'Uruz': 'LIFE', 'Anima': 'LIFE', 'Zoe': 'LIFE',
    'Anaerobic': 'DEATH', 'Thanatos': 'DEATH',
    'Gebo': 'GRAVITY', 'Cosmos': 'GRAVITY', 'TheOne': 'GRAVITY',
    'Ansuz': 'KNOWLEDGE', 'Logos': 'KNOWLEDGE', 'Eye': 'KNOWLEDGE',
    'Ehwaz': 'SPACE', 'Aether': 'SPACE',
    'Hagalaz': 'CHAOS', 'Entropia': 'CHAOS', 'Chaos': 'CHAOS', 'Antagonia': 'CHAOS',
    'Wunjo': 'ORDER', 'Nauthiz': 'ORDER', 'Eihwaz': 'ORDER', 'Algiz': 'ORDER',
    'Tiwaz': 'ORDER', 'Synthesis': 'ORDER',
    'Jera': 'TIME', 'Chronos': 'TIME', 'Kairos': 'TIME', 'Dagaz': 'TIME', 'Scale': 'TIME',
    'Perthro': 'ILLUSION', 'Wyrd': 'ILLUSION',
    'Balance': 'BLOOD',
    'Berkana': 'NATURE', 'Inguz': 'NATURE', 'Physis': 'NATURE',
    'Mannaz': 'MEMORY', 'Othala': 'MEMORY', 'Akasha': 'MEMORY',
    'Laguz': 'WIND',
}

saved = 0
for name, school in SCHOOL.items():
    path = '/Game/SangiusTerra/Data/Runes/Rune_%s' % name
    asset = unreal.load_asset(path)
    if asset is None:
        unreal.log_warning('RUNESCHOOL %s MISSING' % name)
        continue
    asset.set_editor_property('element', getattr(unreal.Element, school))
    if unreal.EditorAssetLibrary.save_asset(path, only_if_is_dirty=False):
        saved += 1
        unreal.log_warning('RUNESCHOOL %s -> %s saved' % (name, school))
    else:
        unreal.log_warning('RUNESCHOOL %s -> %s SAVE_FAILED' % (name, school))
unreal.log_warning('RUNESCHOOL_DONE saved=%d / %d' % (saved, len(SCHOOL)))
