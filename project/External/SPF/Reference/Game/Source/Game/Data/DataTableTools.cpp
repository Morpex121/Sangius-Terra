#include "DataTableTools.h"
#include "Engine/DataTable.h"

bool UDataTableTools::SetTableRowStruct(UDataTable* Table, UScriptStruct* NewStruct)
{
#if WITH_EDITOR
	if (!Table || !NewStruct)
	{
		return false;
	}
	Table->Modify();
	Table->EmptyTable();
	Table->RowStruct = NewStruct;
	Table->MarkPackageDirty();
	return true;
#else
	return false;
#endif
}