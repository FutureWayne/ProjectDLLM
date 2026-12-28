// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "GameplayTagContainer.h"
#include "Inventory/ArenaSkillSettings.h"
#include "NativeGameplayTags.h"
#include "Templates/SubclassOf.h"

class UArenaAbilitySet;
class UArenaDeploymentDefinitionData;
class AActor;
class UArenaGrenadeDefinitionData;
class UArenaInventoryItemDefinition;
class UArenaInventoryItemInstance;

ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_LoadoutType_Grenade_PrimaryGrenade);
ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_LoadoutType_Grenade_SecondaryGrenade);
ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_LoadoutType_Ability_DeploymentAbility);
ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_LoadoutType_Ability_MovementAbility);

/** Read-only view of all grant-bearing fragments. Never retained across inventory operations. */
struct ARENA_API FArenaItemGrant
{
	FGameplayTag Slot;
	const UArenaAbilitySet* AbilitySet = nullptr;
	const UArenaGrenadeDefinitionData* Grenade = nullptr;
	const UArenaDeploymentDefinitionData* Deployment = nullptr;

	bool Resolve(TSubclassOf<UArenaInventoryItemDefinition> Definition, FGameplayTag ExpectedSlot = FGameplayTag());
	bool Resolve(const UArenaInventoryItemDefinition& Definition, FGameplayTag ExpectedSlot = FGameplayTag());
	bool RequiresPawn() const;
	UArenaInventoryItemInstance* CreateInstance(AActor* Owner) const;
	static bool SupportsGrenade(FGameplayTag InSlot, const UArenaGrenadeDefinitionData* Definition);
};

enum class EArenaLoadoutAction : uint8
{
	Grant,
	Configure,
	Reset,
	Remove
};

/** Synchronous request. Grant writes the new instance back only after the entire batch succeeds. */
struct ARENA_API FArenaLoadoutChange
{
	EArenaLoadoutAction Action = EArenaLoadoutAction::Grant;
	FGameplayTag Slot;
	TSubclassOf<UArenaInventoryItemDefinition> Definition;
	UArenaInventoryItemInstance* Item = nullptr;
	int32 StackCount = 1;

	const UArenaGrenadeDefinitionData* Grenade = nullptr;
	FArenaMobilitySettings Mobility;
	FArenaDeploymentSettings Deployment;
};
