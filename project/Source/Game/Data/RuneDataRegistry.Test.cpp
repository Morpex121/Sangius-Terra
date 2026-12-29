#include "Data/RuneDataRegistry.h"

#include "Data/RuneEffectScalarParity.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRuneDataParityTest,
	"Game.Data.RuneParity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRuneDataParityTest::RunTest(const FString& Parameters)
{
	const int32 RuneCount = static_cast<int32>(ERuneId::Eye) + 1;
	TSet<ERuneId> SeenIds;

	for (int32 Index = 0; Index < RuneCount; ++Index)
	{
		const ERuneId RuneId = static_cast<ERuneId>(Index);
		URuneData* RuneData = URuneDataRegistry::GetRuneData(RuneId);
		TestNotNull(FString::Printf(TEXT("Asset exists for rune %d"), Index), RuneData);
		if (!RuneData)
		{
			continue;
		}

		TestEqual(FString::Printf(TEXT("Asset RuneId matches enum %d"), Index), RuneData->RuneId, RuneId);
		TestTrue(FString::Printf(TEXT("Rune %d has a true name"), Index), !RuneData->TrueName.IsEmpty());
		TestEqual(FString::Printf(TEXT("Rune %d uses legacy default magnitude"), Index), RuneData->MagnitudeDefault, 1.0f);
		TestEqual(FString::Printf(TEXT("Rune %d has the canonical default resonance cost"), Index), RuneData->ResonanceCost, 0.0f);

		// DATA-1/F1: asset EffectScalars == RuneTuning constants, every channel
		// (absent key == 0). Fails if the generator save was skipped (D5 dirty trap).
		const TMap<FName, float> Expected = F1RuneScalarParity::ExpectedScalars(RuneId);
		int32 ColumnCount = 0;
		const F1RuneScalarParity::FCsvColumn* Columns = F1RuneScalarParity::CsvColumns(ColumnCount);
		for (int32 c = 0; c < ColumnCount; ++c)
		{
			const float ExpectedValue = Expected.FindRef(FName(Columns[c].Key));
			const float AssetValue = F1RuneScalarParity::AssetScalar(RuneData, Columns[c].Key);
			TestEqual(FString::Printf(TEXT("Rune %d scalar %s"), Index, Columns[c].Key),
				AssetValue, ExpectedValue, 1e-4f);
		}

		TestTrue(FString::Printf(TEXT("Rune %d is unique"), Index), !SeenIds.Contains(RuneData->RuneId));
		SeenIds.Add(RuneData->RuneId);
	}

	TestEqual(TEXT("All ERuneId values resolve uniquely"), SeenIds.Num(), RuneCount);
	return true;
}
