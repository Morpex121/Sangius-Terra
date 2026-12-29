#pragma once

#include "CoreMinimal.h"
#include "RuneTypes.generated.h"

UENUM(BlueprintType)
enum class ERuneId : uint8
{
	Fehu UMETA(DisplayName = "Феу"),
	Isa UMETA(DisplayName = "Иса"),
	Raidho UMETA(DisplayName = "Райдо"),
	Uruz UMETA(DisplayName = "Уруз"),
	Ansuz UMETA(DisplayName = "Ансуз"),
	Gebo UMETA(DisplayName = "Гебо"),
	Wunjo UMETA(DisplayName = "Вуньо"),
	Hagalaz UMETA(DisplayName = "Хагалаз"),
	Nauthiz UMETA(DisplayName = "Наутиз"),
	Perthro UMETA(DisplayName = "Пертро"),
	Jera UMETA(DisplayName = "Йера"),
	Eihwaz UMETA(DisplayName = "Эйваз"),
	Algiz UMETA(DisplayName = "Альгиз"),
	Sowilo UMETA(DisplayName = "Соулу"),
	Tiwaz UMETA(DisplayName = "Тейваз"),
	Berkana UMETA(DisplayName = "Беркана"),
	Ehwaz UMETA(DisplayName = "Эваз"),
	Mannaz UMETA(DisplayName = "Манназ"),
	Laguz UMETA(DisplayName = "Лагуз"),
	Inguz UMETA(DisplayName = "Ингуз"),
	Dagaz UMETA(DisplayName = "Дагаз"),
	Othala UMETA(DisplayName = "Отала"),
	Wyrd UMETA(DisplayName = "Вирд"),
	Anaerobic UMETA(DisplayName = "Анаероб"),
	Chronos UMETA(DisplayName = "Хронос"),
	Kairos UMETA(DisplayName = "Каирос"),
	Entropia UMETA(DisplayName = "Энтропия"),
	Synthesis UMETA(DisplayName = "Синтез"),
	Aether UMETA(DisplayName = "Эфир"),
	Anima UMETA(DisplayName = "Анима"),
	Physis UMETA(DisplayName = "Фюзис"),
	Logos UMETA(DisplayName = "Логос"),
	Chaos UMETA(DisplayName = "Хаос"),
	Cosmos UMETA(DisplayName = "Космос"),
	Zoe UMETA(DisplayName = "Зоя"),
	Thanatos UMETA(DisplayName = "Танатос"),
	Balance UMETA(DisplayName = "Баланс"),
	Antagonia UMETA(DisplayName = "Антагония"),
	Akasha UMETA(DisplayName = "Акаша"),
	TheOne UMETA(DisplayName = "Единое"),
	Spark UMETA(DisplayName = "Искра"),
	Scale UMETA(DisplayName = "Чешуя"),
	Claw UMETA(DisplayName = "Коготь"),
	Eye UMETA(DisplayName = "Око")
};

// OWNER universal fracture: the CUT rune mapping (single authority). Claw
// ("Коготь") is the picker rune whose lead position routes a production cast
// straight to FractureGC source-mesh cutting — no thermal shock required.
// Inline + unique namespace: unity-blob safe (AGENTS §3).
namespace RuneCutMapping
{
	inline bool IsCutRune(ERuneId Id) { return Id == ERuneId::Claw; }
}

USTRUCT(BlueprintType)
struct GAME_API FRune
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes")
	ERuneId Id = ERuneId::Fehu;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes",
		meta = (ClampMin = "0.1", ClampMax = "10.0"))
	float Magnitude = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes")
	FVector Direction = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct GAME_API FRuneChain
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Runes")
	TArray<FRune> Runes;

	bool operator==(const FRuneChain& Other) const
	{
		if (Runes.Num() != Other.Runes.Num())
		{
			return false;
		}
		for (int32 Index = 0; Index < Runes.Num(); ++Index)
		{
			if (Runes[Index].Id != Other.Runes[Index].Id)
			{
				return false;
			}
		}
		return true;
	}

	friend uint32 GetTypeHash(const FRuneChain& Chain)
	{
		uint32 Hash = 0;
		for (const FRune& Rune : Chain.Runes)
		{
			Hash = HashCombine(Hash, static_cast<uint32>(Rune.Id));
		}
		return Hash;
	}

	bool IsValid() const
	{
		// The chain ceiling is the canon absolute limit (15, docs/CANON.md 7).
		// Resonance decides how much of that ceiling is reachable per caster
		// (FRuneCastLimits); this check only guards the structural maximum.
		return Runes.Num() >= 1 && Runes.Num() <= 15;
	}
};
