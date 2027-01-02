// Copyright Ludens Studio. All Rights Reserved.

#include "Weapon/ArenaHeldGrenadeComponent.h"

#include "AbilitySystemComponent.h"
#include "GameFramework/Actor.h"
#include "Net/UnrealNetwork.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaHeldGrenadeComponent)

UArenaHeldGrenadeComponent::UArenaHeldGrenadeComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UArenaHeldGrenadeComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ThisClass, bIsReleased);
}

void UArenaHeldGrenadeComponent::TrackRelease(UAbilitySystemComponent* AbilitySystem, FGameplayTag Slot)
{
	// Cooking can start the cooldown long before a release. Only observe its removal.
	if (bIsReleased || !GetOwner()->HasAuthority() || !IsValid(AbilitySystem) || !AbilitySystem->HasMatchingGameplayTag(Slot))
	{
		return;
	}

	ObservedAbilitySystem = AbilitySystem;
	CooldownSlot = Slot;
	CooldownHandle = AbilitySystem->RegisterGameplayTagEvent(Slot, EGameplayTagEventType::NewOrRemoved)
		.AddUObject(this, &ThisClass::HandleCooldownChanged);
	bIsReleased = true;
	GetOwner()->ForceNetUpdate();
	OnRep_Released();
}

void UArenaHeldGrenadeComponent::HandleCooldownChanged(FGameplayTag Tag, int32 Count)
{
	if (Count == 0)
	{
		StopTracking();
		bIsReleased = false;
		GetOwner()->ForceNetUpdate();
		OnRep_Released();
	}
}

void UArenaHeldGrenadeComponent::StopTracking()
{
	if (UAbilitySystemComponent* AbilitySystem = ObservedAbilitySystem.Get())
	{
		AbilitySystem->UnregisterGameplayTagEvent(CooldownHandle, CooldownSlot, EGameplayTagEventType::NewOrRemoved);
	}
	ObservedAbilitySystem.Reset();
	CooldownHandle.Reset();
}

void UArenaHeldGrenadeComponent::OnRep_Released()
{
	if (GetNetMode() != NM_DedicatedServer)
	{
		OnReleaseChanged(bIsReleased);
	}
}

void UArenaHeldGrenadeComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopTracking();
	Super::EndPlay(EndPlayReason);
}
