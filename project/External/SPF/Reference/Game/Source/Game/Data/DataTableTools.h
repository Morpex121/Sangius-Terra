#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "DataTableTools.generated.h"

class UDataTable;
class UScriptStruct;

// Editor-side data utilities. RowStruct is read-only through Python
// set_editor_property, so retyping a DataTable from automation scripts
// goes through this helper.
UCLASS()
class GAME_API UDataTableTools : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// Clears all rows (they belong to the old struct) and swaps RowStruct.
	// Refill rows afterwards, e.g. via DataTableFunctionLibrary.fill_data_table_from_json_string.
	UFUNCTION(BlueprintCallable, Category = "Sangius Terra|Data")
	static bool SetTableRowStruct(UDataTable* Table, UScriptStruct* NewStruct);
};