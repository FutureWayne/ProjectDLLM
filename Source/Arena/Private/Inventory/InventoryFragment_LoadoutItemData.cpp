// Copyright Ludens Studio. All Rights Reserved.


#include "Inventory/InventoryFragment_LoadoutItemData.h"

#include "AbilitySystem/Ability/ArenaGameplayAbility_Dash.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_Deploy.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_Roll.h"
#include "AbilitySystem/ArenaAbilitySet.h"
#include "AbilitySystem/ArenaGameplayAbility.h"
#include "ArenaGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Grenade_PrimaryGrenade, "LoadoutType.Grenade.PrimaryGrenade");
UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Grenade_SecondaryGrenade, "LoadoutType.Grenade.SecondaryGrenade");
UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Ability_DeploymentAbility, "LoadoutType.Ability.DeploymentAbility");
UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Ability_MovementAbility, "LoadoutType.Ability.MovementAbility");

const UClass* UInventoryFragment_LoadoutItemData::GetSlotAbility(FGameplayTag Slot, const UArenaAbilitySet* Set)
{
	if (!IsValid(Set) || !Set->GrantsOnlyAbilities() || Set->GetAbilityGrants().Num() != 1)
	{
		return nullptr;
	}

	const FArenaAbilitySet_GameplayAbility& Grant = Set->GetAbilityGrants()[0];
	const UClass* Ability = Grant.Ability.Get();
	if (!IsValid(Ability) || Ability->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists) ||
		Grant.AbilityLevel <= 0 || Grant.Ability.GetDefaultObject()->GetActivationPolicy() == EArenaAbilityActivationPolicy::OnSpawn ||
		Grant.Ability.GetDefaultObject()->GetInstancingPolicy() != EGameplayAbilityInstancingPolicy::InstancedPerActor)
	{
		return nullptr;
	}

	if (Slot == TAG_LoadoutType_Ability_MovementAbility)
	{
		return Grant.InputTag == ArenaGameplayTags::InputTag_Mobility && (Ability->IsChildOf(UArenaGameplayAbility_Roll::StaticClass()) ||
			Ability->IsChildOf(UArenaGameplayAbility_Dash::StaticClass())) ? Ability : nullptr;
	}
	if (Slot == TAG_LoadoutType_Ability_DeploymentAbility)
	{
		return Grant.InputTag == ArenaGameplayTags::InputTag_Deploy && Ability->IsChildOf(UArenaGameplayAbility_Deploy::StaticClass()) ? Ability : nullptr;
	}

	const bool bGrenadeInput = (Slot == TAG_LoadoutType_Grenade_PrimaryGrenade && Grant.InputTag == ArenaGameplayTags::InputTag_GrenadePrimary) ||
		(Slot == TAG_LoadoutType_Grenade_SecondaryGrenade && Grant.InputTag == ArenaGameplayTags::InputTag_GrenadeSpecial);
	return bGrenadeInput && Ability->IsChildOf(UArenaGameplayAbility_GrenadeFire::StaticClass()) ? Ability : nullptr;
}

bool UInventoryFragment_LoadoutItemData::IsCombatInput(FGameplayTag Input)
{
	return Input == ArenaGameplayTags::InputTag_GrenadePrimary || Input == ArenaGameplayTags::InputTag_GrenadeSpecial ||
		Input == ArenaGameplayTags::InputTag_Mobility || Input == ArenaGameplayTags::InputTag_Deploy;
}

FText UInventoryFragment_LoadoutItemData::GetItemDisplayText() const
{
	const UArenaInventoryItemDefinition* Definition = GetTypedOuter<UArenaInventoryItemDefinition>();
	return Definition ? Definition->DisplayName : FText::GetEmpty();
}
