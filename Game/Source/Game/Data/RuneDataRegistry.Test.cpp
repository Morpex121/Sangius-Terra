#include "Data/RuneDataRegistry.h"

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
		TestTrue(FString::Printf(TEXT("Rune %d is unique"), Index), !SeenIds.Contains(RuneData->RuneId));
		SeenIds.Add(RuneData->RuneId);
	}

	TestEqual(TEXT("All ERuneId values resolve uniquely"), SeenIds.Num(), RuneCount);
	return true;
}
