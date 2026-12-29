// DATA-1/F1: ONE reimport guard for ALL data generators (D5 loss class).
//
// History of the loss class this guard kills:
//   (1) ImportFromRow does not MarkPackageDirty -> save(only_if_is_dirty=True)
//       silently skipped 4194 material assets (kept default MaterialType=Stone);
//   (2) legacy-repair in load_rows OVERWROTE the decomposes flag (WhaleBlubber/
//       VenomSac) instead of merging;
//   (3) generate_rune_assets.py reset description/synergies/opposites and never
//       persisted effect scalars.
//
// Method: dump EVERY reflected UPROPERTY of every disk asset (ExportTextItem),
// run the generator's import path again, dump again, and fail on ANY field that
// changed or disappeared. Materials: C++ UMaterialData::ImportFromRow with the
// current CSV row (the exact call the Python generator makes). Runes: the
// generator is Python-only, so the guard (a) pins disk EffectScalars against the
// RuneTuning constants (fails when the save was skipped), (b) replays the CSV
// scalar merge in C++ and requires every metadata field to survive unchanged,
// (c) round-trips the asset through UObject duplication (serialize path).
// Physical materials: postconditions of generate_physical_material_assets.py
// (RaiseMassToPower=1, Density=Profile.Density_kgm3/1000).
//
// Unity-build discipline (AGENTS §3): helpers carry the ReimportGuard prefix in
// a named namespace; no file-scope `using namespace`.

#include "Misc/AutomationTest.h"
#include "MaterialData.h"
#include "Data/RuneDataRegistry.h"
#include "Data/RuneEffectScalarParity.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/ARFilter.h"
#include "PhysicalMaterials/PhysicalMaterial.h"

namespace ReimportGuard
{
    // Full reflected-field dump: property name -> exported text. Covers floats,
    // bools, enums, FName, TMap and soft object pointers via ExportTextItem.
    // FText is compared by DISPLAY value: ExportTextItem_Direct emits
    // NSLOCTEXT("", "KEY", "text") for localized disk texts, but ImportFromRow
    // rebuilds FText from the raw CSV string without a localization key, so the
    // full export differs while the data is identical (run-20261122-205816:
    // 6542 false "losses"). Real text changes still fail: ToString() differs.
    static TMap<FName, FString> DumpFields(const UObject* Obj)
    {
        TMap<FName, FString> Out;
        for (TFieldIterator<FProperty> It(Obj->GetClass()); It; ++It)
        {
            const FProperty* Prop = *It;
            FString Value;
            if (const FTextProperty* TextProp = CastField<FTextProperty>(Prop))
            {
                Value = TextProp->GetPropertyValue_InContainer(Obj).ToString();
            }
            else
            {
                Prop->ExportTextItem_Direct(Value, Prop->ContainerPtrToValuePtr<void>(Obj),
                    nullptr, const_cast<UObject*>(Obj), PPF_None);
            }
            Out.Add(Prop->GetFName(), MoveTemp(Value));
        }
        return Out;
    }

    static int32 CountFieldDiffs(const TMap<FName, FString>& Before,
        const TMap<FName, FString>& After, const FString& Label, FAutomationTestBase& Test)
    {
        int32 Diffs = 0;
        for (const TPair<FName, FString>& Pair : Before)
        {
            const FString* NewValue = After.Find(Pair.Key);
            if (!NewValue || *NewValue != Pair.Value)
            {
                ++Diffs;
                if (Diffs <= 20)
                {
                    Test.AddError(FString::Printf(TEXT("%s.%s lost/changed: '%s' -> '%s'"),
                        *Label, *Pair.Key.ToString(), *Pair.Value,
                        NewValue ? **NewValue : TEXT("<absent>")));
                }
            }
        }
        for (const TPair<FName, FString>& Pair : After)
        {
            if (!Before.Contains(Pair.Key))
            {
                ++Diffs;
                if (Diffs <= 20)
                {
                    Test.AddError(FString::Printf(TEXT("%s.%s appeared out of nowhere"),
                        *Label, *Pair.Key.ToString()));
                }
            }
        }
        return Diffs;
    }

    static TArray<FString> ParseCsvLine(const FString& Line)
    {
        TArray<FString> Out;
        FString Cur;
        bool bInQuotes = false;
        for (int32 i = 0; i < Line.Len(); ++i)
        {
            const TCHAR C = Line[i];
            if (bInQuotes)
            {
                if (C == TEXT('"'))
                {
                    if (i + 1 < Line.Len() && Line[i + 1] == TEXT('"')) { Cur += TEXT('"'); ++i; }
                    else { bInQuotes = false; }
                }
                else { Cur += C; }
            }
            else if (C == TEXT('"')) { bInQuotes = true; }
            else if (C == TEXT(',')) { Out.Add(Cur); Cur.Empty(); }
            else { Cur += C; }
        }
        Out.Add(Cur);
        return Out;
    }

    // Mirror of generate_material_assets.py load_rows(), INCLUDING the merge-
    // never-overwrite legacy repair (stray flag in the memory cell). Without the
    // repair the C++ reimport would drop decomposes on WhaleBlubber/VenomSac —
    // exactly loss class (2).
    static bool LoadMaterialRows(TArray<TMap<FString, FString>>& OutRows, int32& OutTotalRows, FString& OutError)
    {
        const FString Path = FPaths::ProjectDir() / TEXT("docs/data/materials.csv");
        FString Content;
        if (!FFileHelper::LoadFileToString(Content, *Path))
        {
            OutError = FString::Printf(TEXT("cannot read %s"), *Path);
            return false;
        }
        TArray<FString> Lines;
        Content.ParseIntoArrayLines(Lines, true);
        if (Lines.Num() < 2) { OutError = TEXT("materials.csv has no data rows"); return false; }
        OutTotalRows = Lines.Num() - 1;
        const TArray<FString> Header = ParseCsvLine(Lines[0]);
        const TSet<FString> FlagNames = { TEXT("inert"), TEXT("corrosive"), TEXT("edible"),
            TEXT("toxic"), TEXT("dust"), TEXT("paramagnetic") };
        for (int32 i = 1; i < Lines.Num(); ++i)
        {
            TArray<FString> Values = ParseCsvLine(Lines[i]);
            if (Values.Num() != Header.Num())
            {
                OutError = FString::Printf(TEXT("materials.csv line %d: %d cells, expected %d"),
                    i + 1, Values.Num(), Header.Num());
                return false;
            }
            if (FlagNames.Contains(Values[16].ToLower()) && Values[17].IsNumeric())
            {
                const FString Moved = Values[16];
                TArray<FString> Kept;
                Values[19].ParseIntoArray(Kept, TEXT("|"), true);
                if (!Kept.Contains(Moved)) { Kept.Add(Moved); }
                Values[19] = FString::Join(Kept, TEXT("|"));
                Values[16].Empty();
            }
            TMap<FString, FString> Row;
            for (int32 c = 0; c < Header.Num(); ++c) { Row.Add(Header[c], Values[c]); }
            const FString Id = Row.FindRef(TEXT("id"));
            if (!Id.StartsWith(TEXT("Relic")) && Id != TEXT("DragonBlood")
                && Id != TEXT("AldrinsStaff") && Id != TEXT("VoidseedFlower"))
            {
                OutRows.Add(MoveTemp(Row));
            }
        }
        return true;
    }

    static bool LoadRuneRows(TMap<FString, TMap<FString, FString>>& OutRows, FString& OutError)
    {
        const FString Path = FPaths::ProjectDir() / TEXT("docs/data/runes.csv");
        FString Content;
        if (!FFileHelper::LoadFileToString(Content, *Path))
        {
            OutError = FString::Printf(TEXT("cannot read %s"), *Path);
            return false;
        }
        TArray<FString> Lines;
        Content.ParseIntoArrayLines(Lines, true);
        if (Lines.Num() < 2) { OutError = TEXT("runes.csv has no data rows"); return false; }
        const TArray<FString> Header = ParseCsvLine(Lines[0]);
        for (int32 i = 1; i < Lines.Num(); ++i)
        {
            const TArray<FString> Values = ParseCsvLine(Lines[i]);
            if (Values.Num() != Header.Num())
            {
                OutError = FString::Printf(TEXT("runes.csv line %d: %d cells, expected %d"),
                    i + 1, Values.Num(), Header.Num());
                return false;
            }
            TMap<FString, FString> Row;
            for (int32 c = 0; c < Header.Num(); ++c) { Row.Add(Header[c], Values[c]); }
            OutRows.Add(Row.FindRef(TEXT("rune_id")), MoveTemp(Row));
        }
        return true;
    }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReimportNoFieldLossTest, "Game.Data.ReimportNoFieldLoss",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FReimportNoFieldLossTest::RunTest(const FString& Parameters)
{
    namespace RG = ReimportGuard;
    FAssetRegistryModule& AssetRegistry =
        FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry"));

    // --- Materials: every CSV row, every UPROPERTY, ImportFromRow idempotence ---
    TArray<TMap<FString, FString>> MaterialRows;
    int32 TotalMaterialRows = 0;
    FString Error;
    if (!RG::LoadMaterialRows(MaterialRows, TotalMaterialRows, Error)) { AddError(Error); return false; }
    TestTrue(TEXT("materials.csv has data rows"), TotalMaterialRows >= 1);
    TestEqual(TEXT("guard: no CSV material row is silently dropped"), MaterialRows.Num(), TotalMaterialRows);

    FARFilter MaterialFilter;
    MaterialFilter.ClassPaths.Add(UMaterialData::StaticClass()->GetClassPathName());
    MaterialFilter.PackagePaths.Add(TEXT("/Game/SangiusTerra/Data/Materials"));
    MaterialFilter.bRecursivePaths = true;
    TArray<FAssetData> MaterialAssets;
    AssetRegistry.Get().GetAssets(MaterialFilter, MaterialAssets);
    TMap<FName, FAssetData> MaterialsByName;
    for (const FAssetData& AssetData : MaterialAssets)
    {
        MaterialsByName.FindOrAdd(AssetData.AssetName) = AssetData;
    }

    int32 MaterialLosses = 0;
    for (const TMap<FString, FString>& Row : MaterialRows)
    {
        const FString Id = Row.FindRef(TEXT("id"));
        const FAssetData* Found = MaterialsByName.Find(FName(*Id));
        UMaterialData* Asset = Found ? Cast<UMaterialData>(Found->GetAsset()) : nullptr;
        if (!Asset)
        {
            ++MaterialLosses;
            if (MaterialLosses <= 20) { AddError(FString::Printf(TEXT("guard: no material asset for %s"), *Id)); }
            continue;
        }
        const TMap<FName, FString> Before = RG::DumpFields(Asset);
        if (!UMaterialData::ImportFromRow(Asset, Row))
        {
            ++MaterialLosses;
            if (MaterialLosses <= 20) { AddError(FString::Printf(TEXT("guard: ImportFromRow rejected %s"), *Id)); }
            continue;
        }
        const TMap<FName, FString> After = RG::DumpFields(Asset);
        MaterialLosses += RG::CountFieldDiffs(Before, After, Id, *this);
    }
    TestEqual(TEXT("material reimport field losses"), MaterialLosses, 0);
    // --- Runes: all 44, every UPROPERTY, metadata must survive the merge -----
    TMap<FString, TMap<FString, FString>> RuneRows;
    if (!RG::LoadRuneRows(RuneRows, Error)) { AddError(Error); return false; }
    TestEqual(TEXT("guard: rune rows"), RuneRows.Num(), 44);

    int32 ColumnCount = 0;
    const F1RuneScalarParity::FCsvColumn* Columns = F1RuneScalarParity::CsvColumns(ColumnCount);
    const int32 RuneCount = static_cast<int32>(ERuneId::Eye) + 1;
    int32 RuneLosses = 0;
    for (int32 Index = 0; Index < RuneCount; ++Index)
    {
        const ERuneId Id = static_cast<ERuneId>(Index);
        URuneData* Asset = URuneDataRegistry::GetRuneData(Id);
        const FString RuneName = StaticEnum<ERuneId>()->GetNameStringByValue(static_cast<int64>(Id));
        if (!Asset)
        {
            ++RuneLosses;
            AddError(FString::Printf(TEXT("guard: no rune asset for %s"), *RuneName));
            continue;
        }
        const TMap<FName, FString> Before = RG::DumpFields(Asset);

        // (a) Disk scalars == RuneTuning constants. If the generator's save was
        // skipped (D5 dirty trap), the assets still carry defaults and fail here.
        const TMap<FName, float> Expected = F1RuneScalarParity::ExpectedScalars(Id);
        for (int32 c = 0; c < ColumnCount; ++c)
        {
            const float ExpectedValue = Expected.FindRef(FName(Columns[c].Key));
            const float AssetValue = F1RuneScalarParity::AssetScalar(Asset, Columns[c].Key);
            if (FMath::Abs(AssetValue - ExpectedValue) > 1e-4f)
            {
                ++RuneLosses;
                if (RuneLosses <= 20)
                {
                    AddError(FString::Printf(TEXT("guard: %s.%s asset %g != RuneTuning %g (save skipped?)"),
                        *RuneName, Columns[c].Key, AssetValue, ExpectedValue));
                }
            }
        }

        // (b) Replay the generator's CSV scalar merge in C++ (the rune generator
        // is Python-only). Every field — metadata included — must stay identical:
        // the disk state already equals the CSV after a correct generator run.
        const TMap<FString, FString>* RuneRow = RuneRows.Find(RuneName);
        if (!RuneRow)
        {
            ++RuneLosses;
            AddError(FString::Printf(TEXT("guard: runes.csv has no row for %s"), *RuneName));
        }
        else
        {
            TMap<FName, float> Merged;
            for (int32 c = 0; c < ColumnCount; ++c)
            {
                Merged.Add(FName(Columns[c].Key), FCString::Atof(*RuneRow->FindRef(Columns[c].Column)));
            }
            Asset->EffectScalars = Merged;
            const TMap<FName, FString> After = RG::DumpFields(Asset);
            RuneLosses += RG::CountFieldDiffs(Before, After, RuneName, *this);
        }

        // (c) Serialize round-trip: UObject duplication must preserve every field.
        const URuneData* Duplicate = DuplicateObject<URuneData>(Asset, GetTransientPackage());
        if (!Duplicate)
        {
            ++RuneLosses;
            AddError(FString::Printf(TEXT("guard: duplication failed for %s"), *RuneName));
        }
        else
        {
            const TMap<FName, FString> RoundTrip = RG::DumpFields(Duplicate);
            RuneLosses += RG::CountFieldDiffs(Before, RoundTrip, RuneName + TEXT(".serialize"), *this);
        }
    }
    TestEqual(TEXT("rune reimport field losses"), RuneLosses, 0);

    // --- Physical materials: mass-exponent generator postconditions ----------
    FARFilter PhysFilter;
    PhysFilter.ClassPaths.Add(UPhysicalMaterial::StaticClass()->GetClassPathName());
    // PM_* assets are URunePhysicalMaterial, a UPhysicalMaterial subclass:
    // the exact-class filter matched nothing (run-20261122-205816). Include
    // subclasses, mirroring generate_physical_material_assets.py's ARFilter.
    PhysFilter.bRecursiveClasses = true;
    PhysFilter.PackagePaths.Add(TEXT("/Game/SangiusTerra"));
    PhysFilter.bRecursivePaths = true;
    TArray<FAssetData> PhysAssets;
    AssetRegistry.Get().GetAssets(PhysFilter, PhysAssets);
    TestTrue(TEXT("guard: physical material assets exist"), PhysAssets.Num() > 0);
    int32 PhysLosses = 0;
    for (const FAssetData& AssetData : PhysAssets)
    {
        UObject* Phys = AssetData.GetAsset();
        const FString PhysName = AssetData.AssetName.ToString();
        if (!Phys)
        {
            ++PhysLosses;
            if (PhysLosses <= 20) { AddError(FString::Printf(TEXT("guard: cannot load %s"), *PhysName)); }
            continue;
        }
        const FFloatProperty* ExponentProp = FindFProperty<FFloatProperty>(Phys->GetClass(), TEXT("RaiseMassToPower"));
        const FFloatProperty* DensityProp = FindFProperty<FFloatProperty>(Phys->GetClass(), TEXT("Density"));
        if (!ExponentProp || !DensityProp)
        {
            ++PhysLosses;
            if (PhysLosses <= 20) { AddError(FString::Printf(TEXT("guard: %s missing mass properties"), *PhysName)); }
            continue;
        }
        const float Exponent = ExponentProp->GetPropertyValue_InContainer(Phys);
        if (FMath::Abs(Exponent - 1.0f) > 1e-6f)
        {
            ++PhysLosses;
            if (PhysLosses <= 20)
            {
                AddError(FString::Printf(TEXT("guard: %s RaiseMassToPower %g != 1 (generator save skipped?)"),
                    *PhysName, Exponent));
            }
        }
        const FStructProperty* ProfileProp = FindFProperty<FStructProperty>(Phys->GetClass(), TEXT("Profile"));
        if (ProfileProp && ProfileProp->Struct)
        {
            const FFloatProperty* ProfileDensity =
                FindFProperty<FFloatProperty>(ProfileProp->Struct, TEXT("Density_kgm3"));
            if (ProfileDensity)
            {
                const void* ProfilePtr = ProfileProp->ContainerPtrToValuePtr<void>(Phys);
                const float KgM3 = ProfileDensity->GetPropertyValue_InContainer(ProfilePtr);
                const float Gcm3 = DensityProp->GetPropertyValue_InContainer(Phys);
                if (KgM3 > 0.f && FMath::Abs(Gcm3 - KgM3 / 1000.f) > 1e-4f)
                {
                    ++PhysLosses;
                    if (PhysLosses <= 20)
                    {
                        AddError(FString::Printf(TEXT("guard: %s Density %g != profile/1000 %g"),
                            *PhysName, Gcm3, KgM3 / 1000.f));
                    }
                }
            }
        }
    }
    TestEqual(TEXT("physical material generator postcondition losses"), PhysLosses, 0);
    return true;
}