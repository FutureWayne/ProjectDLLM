// Copyright Ludens Studio. All Rights Reserved.


#include "Inventory/InventoryFragment_LoadoutItemData.h"

UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Grenade_PrimaryGrenade, "LoadoutType.Grenade.PrimaryGrenade");
UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Grenade_SecondaryGrenade, "LoadoutType.Grenade.SecondaryGrenade");
UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Ability_DeploymentAbility, "LoadoutType.Ability.DeploymentAbility");
UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Ability_MovementAbility, "LoadoutType.Ability.MovementAbility");

FText UInventoryFragment_LoadoutItemData::GetItemDisplayText() const
{
	const UArenaInventoryItemDefinition* Definition = GetTypedOuter<UArenaInventoryItemDefinition>();
	return Definition ? Definition->DisplayName : FText::GetEmpty();
}