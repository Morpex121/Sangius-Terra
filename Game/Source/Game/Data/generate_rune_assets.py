import unreal

runes = [
    ("Fehu", "Wealth"), ("Isa", "Stillness"), ("Raidho", "Journey"), ("Uruz", "Vitality"),
    ("Ansuz", "Wisdom"), ("Gebo", "Gift"), ("Wunjo", "Joy"), ("Hagalaz", "Disruption"),
    ("Nauthiz", "Need"), ("Perthro", "Mystery"), ("Jera", "Harvest"), ("Eihwaz", "Endurance"),
    ("Algiz", "Protection"), ("Sowilo", "Wholeness"), ("Tiwaz", "Justice"), ("Berkana", "Growth"),
    ("Ehwaz", "Trust"), ("Mannaz", "Humanity"), ("Laguz", "Flow"), ("Inguz", "Potential"),
    ("Dagaz", "Transformation"), ("Othala", "Inheritance"), ("Wyrd", "Fate"), ("Anaerobic", "Breathlessness"),
    ("Chronos", "Time"), ("Kairos", "The Opportune Moment"), ("Entropia", "Dissolution"), ("Synthesis", "Union"),
    ("Aether", "Quintessence"), ("Anima", "Soul"), ("Physis", "Nature"), ("Logos", "Reason"),
    ("Chaos", "Chaos"), ("Cosmos", "Order of the Stars"), ("Zoe", "Life"), ("Thanatos", "Death"),
    ("Balance", "Equilibrium"), ("Antagonia", "Opposition"), ("Akasha", "The Void Archive"), ("TheOne", "Unity"),
    ("Spark", "Dragonfire"), ("Scale", "Ward"), ("Claw", "Ferocity"), ("Eye", "Insight")
]

asset_tools = unreal.AssetToolsHelpers.get_asset_tools()
factory = unreal.DataAssetFactory()
factory.set_editor_property("data_asset_class", unreal.load_class(None, "/Script/Game.RuneData"))
base = "/Game/SangiusTerra/Data/Runes"
created = 0
for rune_id, true_name in runes:
    path = base + "/Rune_" + rune_id
    asset = unreal.load_asset(path)
    if not asset:
        asset = asset_tools.create_asset("Rune_" + rune_id, base, None, factory)
        created += 1
    asset.set_editor_property("true_name", unreal.Text(true_name))
    asset.set_editor_property("description", unreal.Text("The rune of " + true_name + "."))
    asset.set_editor_property("magnitude_default", 1.0)
    asset.set_editor_property("resonance_cost", 0.0)
    asset.set_editor_property("synergies", [])
    asset.set_editor_property("opposites", [])
    unreal.EditorAssetLibrary.save_loaded_asset(asset)
print("RUNE_ASSETS_CREATED=" + str(created))
print("RUNE_ASSETS_TOTAL=" + str(len(runes)))
