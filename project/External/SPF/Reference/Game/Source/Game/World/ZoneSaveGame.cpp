#include "World/ZoneSaveGame.h"
#include "Misc/Paths.h"

FString UZoneSaveGame::ZoneSlotFilePath(FName ZoneId)
{
    // A3: exact on-disk location used by SaveGameToSlot (user index 0).
    return FPaths::ProjectSavedDir() / TEXT("SaveGames") / (ZoneSlotName(ZoneId) + TEXT(".sav"));
}

FString UZoneSaveGame::ZoneSlotName(FName ZoneId)
{
    return FString::Printf(TEXT("ZoneState_%s"), *ZoneId.ToString());
}
