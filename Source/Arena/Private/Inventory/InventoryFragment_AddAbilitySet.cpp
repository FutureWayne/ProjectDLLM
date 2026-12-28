// Copyright Ludens Studio. All Rights Reserved.


#include "Inventory/InventoryFragment_AddAbilitySet.h"

#include "AbilitySystemGlobals.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "Inventory/ArenaInventoryItemInstance.h"

void UInventoryFragment_AddAbilitySet::OnInstanceCreated(UArenaInventoryItemInstance* Instance,
                                                         AActor* OwnerActor)
{
	if (!Instance || !OwnerActor || Instance->GrantAbilitySystem.IsValid())
	{
		return;
	}

	UArenaAbilitySystemComponent* ArenaASC = Cast<UArenaAbilitySystemComponent>(UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(OwnerActor));
	if (ArenaASC && ArenaASC->IsOwnerActorAuthoritative() && IsValid(AbilitySetToApply) && AbilitySetToApply->GrantsOnlyAbilities())
	{
		Instance->GrantAbilitySystem = ArenaASC;
		AbilitySetToApply->GiveToAbilitySystem(ArenaASC, &Instance->GetGrantedHandles(), Instance);
	}
}

void UInventoryFragment_AddAbilitySet::OnInstanceRemoved(UArenaInventoryItemInstance* Instance,
	AActor* OwnerActor)
{
	// The original pawn may have lost its controller or avatar before cleanup.
	if (UArenaAbilitySystemComponent* ArenaASC = Instance ? Instance->GrantAbilitySystem.Get() : nullptr)
	{
		Instance->GrantAbilitySystem.Reset();
		Instance->GetGrantedHandles().TakeFromAbilitySystem(ArenaASC);
	}
}
