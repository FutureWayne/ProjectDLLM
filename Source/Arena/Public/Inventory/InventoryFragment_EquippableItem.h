// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "InventoryFragment_EquippableItem.generated.h"

class UArenaEquipmentDefinition;

/** Optional presentation applied after inventory grants have committed. */
UCLASS()
class ARENA_API UInventoryFragment_EquippableItem : public UArenaInventoryItemFragment
{
	GENERATED_BODY()
	
public:
	void EquipCosmetic(UArenaInventoryItemInstance* Instance, APawn* Pawn) const;
	virtual void OnInstanceRemoved(UArenaInventoryItemInstance* Instance, AActor* OwnerActor) override;

	UPROPERTY(EditAnywhere, Category=Arena)
	TSubclassOf<UArenaEquipmentDefinition> EquipmentDefinition;
};
