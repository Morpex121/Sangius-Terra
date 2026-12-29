#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "MaterialLabGameMode.generated.h"

namespace MaterialLab
{
	constexpr int32 LiveWoodRowCount = 6;
	constexpr float LiveWoodSpacingCm = 1500.f;
	constexpr float LiveWoodRowShiftXcm = -3750.f;
	constexpr float LiveMetalPairYcm = 500.f;
	constexpr float LiveMetalOffsetXcm = 750.f;
	constexpr float LiveBodyZcm = 100.f;
	constexpr int32 LiveCopperSeed = 101;
	constexpr int32 LiveIronSeed = 102;
}

// LAB-1: fills the owner-authored L_MaterialLab map with OUR catalog bodies only.
// Floor/sky/light/PlayerStart already exist in the map; nothing else is spawned.
UCLASS()
class GAME_API AMaterialLabGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	AMaterialLabGameMode();

	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;
};