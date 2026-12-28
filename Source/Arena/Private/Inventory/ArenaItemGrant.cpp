// Copyright Ludens Studio. All Rights Reserved.

#include "Inventory/ArenaItemGrant.h"

#include "AbilitySystem/Ability/ArenaGameplayAbility_FromGrenade.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_FromSkillItem.h"
#include "AbilitySystem/ArenaAbilitySet.h"
#include "AbilitySystem/ArenaGameplayAbility.h"
#include "GameFramework/Actor.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/ArenaShurikenItemInstance.h"
#include "Inventory/ArenaTacticalGrenadeItemInstance.h"
#include "Inventory/InventoryFragment_AddAbilitySet.h"
#include "Inventory/InventoryFragment_DeployDef.h"
#include "Inventory/InventoryFragment_GrenadeDef.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "Weapon/ArenaDeploymentDefinitionData.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

namespace ArenaItemGrants
{
	bool IsConcreteClass(const UClass* Type)
	{
		return IsValid(Type) && !Type->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists);
	}

	bool IsNonCombatSet(const UArenaAbilitySet* Set)
	{
		if (!IsValid(Set) || !Set->GrantsOnlyAbilities())
		{
			return false;
		}
		for (const FArenaAbilitySet_GameplayAbility& Grant : Set->GetAbilityGrants())
		{
			if (!IsConcreteClass(Grant.Ability.Get()) || Grant.AbilityLevel <= 0 ||
				UInventoryFragment_LoadoutItemData::IsCombatInput(Grant.InputTag) ||
				Grant.Ability.GetDefaultObject()->GetActivationPolicy() == EArenaAbilityActivationPolicy::OnSpawn ||
				Grant.Ability->IsChildOf(UArenaGameplayAbility_FromGrenade::StaticClass()) ||
				Grant.Ability->IsChildOf(UArenaGameplayAbility_FromSkillItem::StaticClass()))
			{
				return false;
			}
		}
		return true;
	}
}

bool FArenaItemGrant::RequiresPawn() const
{
	return AbilitySet != nullptr;
}

UArenaInventoryItemInstance* FArenaItemGrant::CreateInstance(AActor* Owner) const
{
	if (Slot == TAG_LoadoutType_Grenade_PrimaryGrenade)
	{
		return NewObject<UArenaShurikenItemInstance>(Owner);
	}
	if (Slot == TAG_LoadoutType_Grenade_SecondaryGrenade)
	{
		return NewObject<UArenaTacticalGrenadeItemInstance>(Owner);
	}
	return NewObject<UArenaInventoryItemInstance>(Owner);
}

bool FArenaItemGrant::SupportsGrenade(FGameplayTag InSlot, const UArenaGrenadeDefinitionData* Definition)
{
	return IsValid(Definition) &&
		((InSlot == TAG_LoadoutType_Grenade_PrimaryGrenade && Definition->IsUsableForSlot(TAG_GrenadeSlot_1)) ||
			(InSlot == TAG_LoadoutType_Grenade_SecondaryGrenade && Definition->IsUsableForSlot(TAG_GrenadeSlot_2)));
}

bool FArenaItemGrant::Resolve(TSubclassOf<UArenaInventoryItemDefinition> Definition, FGameplayTag ExpectedSlot)
{
	if (!IsValid(Definition.Get()))
	{
		*this = FArenaItemGrant();
		return false;
	}
	return Resolve(*Definition.GetDefaultObject(), ExpectedSlot);
}

bool FArenaItemGrant::Resolve(const UArenaInventoryItemDefinition& Definition, FGameplayTag ExpectedSlot)
{
	using namespace ArenaItemGrants;
	*this = FArenaItemGrant();

	// Every fragment runs on creation. Looking up just the first match could hide a second set with an instant effect.
	for (const UArenaInventoryItemFragment* Fragment : Definition.Fragments)
	{
		if (!IsValid(Fragment))
		{
			return false;
		}
		if (const auto* Loadout = Cast<UInventoryFragment_LoadoutItemData>(Fragment))
		{
			if (Slot.IsValid() || !Loadout->LoadoutTypeTag.IsValid())
			{
				return false;
			}
			Slot = Loadout->LoadoutTypeTag;
		}
		else if (const auto* Add = Cast<UInventoryFragment_AddAbilitySet>(Fragment))
		{
			if (AbilitySet || !IsValid(Add->GetAbilitySetToApply()))
			{
				return false;
			}
			AbilitySet = Add->GetAbilitySetToApply();
		}
		else if (const auto* Projectile = Cast<UInventoryFragment_GrenadeDef>(Fragment))
		{
			if (Grenade || !IsValid(Projectile->GetGrenadeDefinitionData()))
			{
				return false;
			}
			Grenade = Projectile->GetGrenadeDefinitionData();
		}
		else if (const auto* Deploy = Cast<UInventoryFragment_DeployDef>(Fragment))
		{
			if (Deployment || !IsValid(Deploy->GetDeployDefinitionData()))
			{
				return false;
			}
			Deployment = Deploy->GetDeployDefinitionData();
		}
	}

	if (ExpectedSlot.IsValid() && ExpectedSlot != Slot)
	{
		return false;
	}

	if (!Slot.IsValid())
	{
		return !Grenade && !Deployment && (!AbilitySet || IsNonCombatSet(AbilitySet));
	}
	if (!UInventoryFragment_LoadoutItemData::GetSlotAbility(Slot, AbilitySet))
	{
		return false;
	}

	if (Slot == TAG_LoadoutType_Grenade_PrimaryGrenade || Slot == TAG_LoadoutType_Grenade_SecondaryGrenade)
	{
		return !Deployment && SupportsGrenade(Slot, Grenade);
	}

	if (Grenade)
	{
		return false;
	}
	if (Slot == TAG_LoadoutType_Ability_DeploymentAbility)
	{
		return Deployment && Deployment->SupportsDeploymentAbility() && IsConcreteClass(Deployment->DeployActor.Get()) &&
			(!Deployment->Payload || (IsValid(Deployment->Payload) && Deployment->Payload->HasSpawnableClass()));
	}
	return Slot == TAG_LoadoutType_Ability_MovementAbility && !Deployment;
}
