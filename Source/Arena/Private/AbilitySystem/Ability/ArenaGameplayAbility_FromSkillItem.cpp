// Copyright Ludens Studio. All Rights Reserved.

#include "AbilitySystem/Ability/ArenaGameplayAbility_FromSkillItem.h"

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "ArenaGameplayTags.h"
#include "Character/ArenaCharacter.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/ArenaInventoryManagerComponent.h"
#include "Messages/ArenaInteractionDurationMessage.h"

bool UArenaGameplayAbility_FromSkillItem::BuildInputEvent(const FGameplayAbilitySpec& Spec, FGameplayEventData& OutEvent) const
{
	OutEvent.EventTag = GetSkillSlot();
	const auto* Item = Cast<UArenaInventoryItemInstance>(Spec.SourceObject.Get());
	const AController* Controller = IsValid(Item) ? Item->GetTypedOuter<AController>() : nullptr;
	if (Controller)
	{
		OutEvent.Instigator = Controller->GetPawn();
		OutEvent.OptionalObject2 = Item;
		OutEvent.InstancedEventData.InitializeAs<FArenaSkillInput>().ConfigurationRevision = Item->GetConfigurationRevision();
	}
	return true;
}

bool UArenaGameplayAbility_FromSkillItem::ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayEventData* Payload) const
{
	if (!IsInstantiated() || !ActorInfo || !ActorInfo->AbilitySystemComponent.IsValid() || !Payload ||
		Payload->EventTag != GetSkillSlot() || Payload->Instigator != ActorInfo->AvatarActor.Get())
	{
		return false;
	}
	const FArenaSkillInput* Input = Payload->InstancedEventData.GetPtr<FArenaSkillInput>();
	const auto* Item = Cast<UArenaInventoryItemInstance>(GetSourceObject(CurrentSpecHandle, ActorInfo));
	// A new grant in the same slot can have the same revision on the same pawn.
	return IsValid(Item) && Payload->OptionalObject2.Get() == Item && Input && Input->ConfigurationRevision != 0 &&
		Input->ConfigurationRevision == Item->GetConfigurationRevision() && Super::ShouldAbilityRespondToEvent(ActorInfo, Payload);
}

const UArenaInventoryItemInstance* UArenaGameplayAbility_FromSkillItem::ResolveSkill(FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo) const
{
	const auto* Character = ActorInfo ? Cast<AArenaCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	if (!IsInstantiated() || !Character || !UArenaAbilitySystemComponent::CanUseCombatInput(Character) ||
		!ActorInfo->AbilitySystemComponent.IsValid() || ActorInfo->AbilitySystemComponent.Get() != Character->GetAbilitySystemComponent())
	{
		return nullptr;
	}

	const FGameplayAbilitySpec* Spec = ActorInfo->AbilitySystemComponent->FindAbilitySpecFromHandle(Handle);
	const auto* Item = Spec ? Cast<UArenaInventoryItemInstance>(Spec->SourceObject.Get()) : nullptr;
	const AController* Controller = Character->GetController();
	const auto* Inventory = Controller ? Controller->FindComponentByClass<UArenaInventoryManagerComponent>() : nullptr;
	if (!IsValid(Item) || Spec->PendingRemove || Spec->GetPrimaryInstance() != this || !Inventory ||
		!Inventory->IsGrantedItem(Item, GetSkillSlot()) || !CanUseSkill(Character, *Item))
	{
		return nullptr;
	}
	return Item;
}

bool UArenaGameplayAbility_FromSkillItem::CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	return ResolveSkill(Handle, ActorInfo) &&
		Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

void UArenaGameplayAbility_FromSkillItem::ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	AArenaCharacter* Character = GetArenaCharacterFromActorInfo();
	const UArenaInventoryItemInstance* Item = ResolveSkill(Handle, ActorInfo);
	if (!Item || !ShouldAbilityRespondToEvent(ActorInfo, TriggerEventData) ||
		!CommitAbility(Handle, ActorInfo, ActivationInfo))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	StartSkill(Character, *Item);
}

void UArenaGameplayAbility_FromSkillItem::NotifyCooldown(AArenaCharacter* Character, FGameplayTag Slot, float Duration) const
{
	if (Character->IsLocallyControlled() && UGameplayMessageSubsystem::HasInstance(Character))
	{
		FArenaInteractionDurationMessage Message;
		Message.Instigator = Character;
		Message.CooldownTag = Slot;
		Message.Duration = Duration;
		UGameplayMessageSubsystem::Get(Character).BroadcastMessage(ArenaGameplayTags::Ability_Grenade_Duration_Message, Message);
	}
}

void UArenaGameplayAbility_FromSkillItem::Finish()
{
	if (IsActive())
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, false);
	}
}
