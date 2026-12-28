// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Inventory/ArenaItemGrant.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "InventoryFragment_LoadoutItemData.generated.h"

class UArenaAbilitySet;

/** Shared slot and presentation data for an inventory item. */
UCLASS()
class ARENA_API UInventoryFragment_LoadoutItemData : public UArenaInventoryItemFragment
{
	GENERATED_BODY()

public:
	/** A combat slot has exactly one ability, bound to its own input. */
	static const UClass* GetSlotAbility(FGameplayTag Slot, const UArenaAbilitySet* Set);
	static bool IsCombatInput(FGameplayTag Input);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arena|Loadout")
	FName ItemDisplayName;

	/** Use the definition's localizable name for both the tile and the selection details. */
	UFUNCTION(BlueprintPure, Category = "Arena|Loadout")
	FText GetItemDisplayText() const;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arena|Loadout")
	FText ItemDescription;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arena|Loadout")
	TObjectPtr<UTexture> IconTexture;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arena|Loadout")
	FGameplayTag LoadoutTypeTag;
};
