import unreal
names = ['Fehu','Isa','Raidho','Uruz','Ansuz','Gebo','Wunjo','Hagalaz','Nauthiz','Perthro','Jera','Eihwaz','Algiz','Sowilo','Tiwaz','Berkana','Ehwaz','Mannaz','Laguz','Inguz','Dagaz','Othala','Wyrd','Anaerobic','Chronos','Kairos','Entropia','Synthesis','Aether','Anima','Physis','Logos','Chaos','Cosmos','Zoe','Thanatos','Balance','Antagonia','Akasha','TheOne','Spark','Scale','Claw','Eye']
counts = {}
for n in names:
    a = unreal.load_asset('/Game/SangiusTerra/Data/Runes/Rune_%s' % n)
    if a is None:
        unreal.log_warning('RUNELEM %s MISSING' % n)
        continue
    el = a.get_editor_property('element')
    key = str(el)
    counts[key] = counts.get(key, 0) + 1
    unreal.log_warning('RUNELEM %s = %s' % (n, key))
unreal.log_warning('RUNELEM_COUNTS %s' % str(counts))
