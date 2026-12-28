#include "Inventory/ArenaInventoryFunctionLibrary.h"

#include "Inventory/ArenaInventoryItemDefinition.h"

//////////////////////////////////////////////////////////////////////
// UArenaInventoryFunctionLibrary

const UArenaInventoryItemFragment* UArenaInventoryFunctionLibrary::FindItemDefinitionFragment(
	TSubclassOf<UArenaInventoryItemDefinition> ItemDef, TSubclassOf<UArenaInventoryItemFragment> FragmentClass)
{
	if (ItemDef != nullptr && FragmentClass != nullptr)
	{
		return GetDefault<UArenaInventoryItemDefinition>(ItemDef)->FindFragmentByClass(FragmentClass);
	}

	return nullptr;
}