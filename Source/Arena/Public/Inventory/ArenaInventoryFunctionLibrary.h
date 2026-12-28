// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Kismet/BlueprintFunctionLibrary.h"
#include "Templates/SubclassOf.h"

#include "ArenaInventoryFunctionLibrary.generated.h"

class UArenaInventoryItemDefinition;
class UArenaInventoryItemFragment;

UCLASS()
class ARENA_API UArenaInventoryFunctionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

	UFUNCTION(BlueprintCallable, meta=(DeterminesOutputType=FragmentClass))
	static const UArenaInventoryItemFragment* FindItemDefinitionFragment(TSubclassOf<UArenaInventoryItemDefinition> ItemDef, TSubclassOf<UArenaInventoryItemFragment> FragmentClass);
};
