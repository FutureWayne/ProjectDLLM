// Copyright Ludens Studio. All Rights Reserved.


#include "Inventory/InventoryFragment_LoadoutItemData.h"

#include "AbilitySystem/Ability/ArenaGameplayAbility_Dash.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_Deploy.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_Roll.h"
#include "AbilitySystem/ArenaAbilitySet.h"
#include "AbilitySystem/ArenaGameplayAbility.h"

UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Grenade_PrimaryGrenade, "LoadoutType.Grenade.PrimaryGrenade");
UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Grenade_SecondaryGrenade, "LoadoutType.Grenade.SecondaryGrenade");
UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Ability_DeploymentAbility, "LoadoutType.Ability.DeploymentAbility");
UE_DEFINE_GAMEPLAY_TAG(TAG_LoadoutType_Ability_MovementAbility, "LoadoutType.Ability.MovementAbility");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Input_PrimaryGrenade, "InputTag.Grenade.Primary");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Input_SecondaryGrenade, "InputTag.Grenade.Special");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Input_Mobility, "InputTag.Mobility");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Input_Deploy, "InputTag.Deploy");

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
		return Grant.InputTag == TAG_Input_Mobility && (Ability->IsChildOf(UArenaGameplayAbility_Roll::StaticClass()) ||
			Ability->IsChildOf(UArenaGameplayAbility_Dash::StaticClass())) ? Ability : nullptr;
	}
	if (Slot == TAG_LoadoutType_Ability_DeploymentAbility)
	{
		return Grant.InputTag == TAG_Input_Deploy && Ability->IsChildOf(UArenaGameplayAbility_Deploy::StaticClass()) ? Ability : nullptr;
	}

	const bool bGrenadeInput = (Slot == TAG_LoadoutType_Grenade_PrimaryGrenade && Grant.InputTag == TAG_Input_PrimaryGrenade) ||
		(Slot == TAG_LoadoutType_Grenade_SecondaryGrenade && Grant.InputTag == TAG_Input_SecondaryGrenade);
	return bGrenadeInput && Ability->IsChildOf(UArenaGameplayAbility_GrenadeFire::StaticClass()) ? Ability : nullptr;
}

bool UInventoryFragment_LoadoutItemData::IsCombatInput(FGameplayTag Input)
{
	return Input == TAG_Input_PrimaryGrenade || Input == TAG_Input_SecondaryGrenade ||
		Input == TAG_Input_Mobility || Input == TAG_Input_Deploy;
}

FText UInventoryFragment_LoadoutItemData::GetItemDisplayText() const
{
	const UArenaInventoryItemDefinition* Definition = GetTypedOuter<UArenaInventoryItemDefinition>();
	return Definition ? Definition->DisplayName : FText::GetEmpty();
}
