// Copyright Ludens Studio. All Rights Reserved.


#include "Inventory/InventoryFragment_EquippableItem.h"

#include "Equipment/ArenaEquipmentInstance.h"
#include "Equipment/ArenaEquipmentManagerComponent.h"
#include "GameFramework/Pawn.h"
#include "Equipment/ArenaEquipmentDefinition.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

void UInventoryFragment_EquippableItem::EquipCosmetic(UArenaInventoryItemInstance* Instance, APawn* Pawn) const
{
	if (!IsValid(Instance) || !IsValid(Pawn) || !Pawn->HasAuthority() || !IsValid(EquipmentDefinition.Get()) || Instance->CosmeticInstance.IsValid())
	{
		return;
	}

	if (auto* Gear = Pawn->FindComponentByClass<UArenaEquipmentManagerComponent>())
	{
		Instance->CosmeticInstance = Gear->EquipItem(EquipmentDefinition);
		if (const UArenaGrenadeDefinitionData* Grenade = Instance->GetCurrentGrenadeDef())
		{
			// Regranting the item does not clear an existing slot cooldown.
			Instance->NotifyGrenadeReleased(Grenade->GrenadeSlotCooldownTag);
		}
	}
}

void UInventoryFragment_EquippableItem::OnInstanceRemoved(UArenaInventoryItemInstance* Instance, AActor* OwnerActor)
{
	UArenaEquipmentInstance* Equipped = Instance ? Instance->CosmeticInstance.Get() : nullptr;
	if (!Equipped)
	{
		return;
	}

	Instance->CosmeticInstance.Reset();
	auto* Gear = OwnerActor ? OwnerActor->FindComponentByClass<UArenaEquipmentManagerComponent>() : nullptr;
	if (Gear && Gear->IsEquipped(Equipped))
	{
		Gear->UnequipItem(Equipped);
	}
}
