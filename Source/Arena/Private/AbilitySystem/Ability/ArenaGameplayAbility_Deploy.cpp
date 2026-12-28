// Copyright Ludens Studio. All Rights Reserved.

#include "AbilitySystem/Ability/ArenaGameplayAbility_Deploy.h"

#include "AbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Character/ArenaCharacter.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/InventoryFragment_DeployDef.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "Weapon/ArenaDeploymentBehaviorComponent.h"
#include "Weapon/ArenaDeploymentDefinitionData.h"

namespace
{
	const UArenaDeploymentDefinitionData* GetDeploymentDefinition(const UArenaInventoryItemInstance& Item)
	{
		const auto* Fragment = Item.FindFragmentByClass<UInventoryFragment_DeployDef>();
		return Fragment ? Fragment->GetDeployDefinitionData() : nullptr;
	}
}

FGameplayTag UArenaGameplayAbility_Deploy::GetSkillSlot() const
{
	return TAG_LoadoutType_Ability_DeploymentAbility;
}

bool UArenaGameplayAbility_Deploy::CanUseSkill(const AArenaCharacter* Character, const UArenaInventoryItemInstance& Item) const
{
	const UArenaDeploymentDefinitionData* Definition = GetDeploymentDefinition(Item);
	return Item.GetSkillSettings<FArenaDeploymentSettings>() && IsValid(Definition) && Definition->SupportsDeploymentAbility();
}

void UArenaGameplayAbility_Deploy::StartSkill(AArenaCharacter* Character, const UArenaInventoryItemInstance& Item)
{
	if (Character->HasAuthority())
	{
		const FArenaDeploymentSettings Settings = *Item.GetSkillSettings<FArenaDeploymentSettings>();
		UArenaDeploymentBehaviorComponent::Deploy(Character, GetDeploymentDefinition(Item), Settings);
	}
	if (Forward)
	{
		GetCurrentActorInfo()->AbilitySystemComponent->PlayMontage(this, GetCurrentActivationInfo(), Forward, 1.0f);
	}
	NotifyCooldown(Character, TAG_LoadoutType_Ability_DeploymentAbility, GetCooldownTimeRemaining());
	Finish();
}
