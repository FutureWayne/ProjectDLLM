// Copyright Ludens Studio. All Rights Reserved.

#include "AbilitySystem/Ability/ArenaGameplayAbility_GrenadeFire.h"

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "ArenaGameplayTags.h"
#include "ArenaLogChannels.h"
#include "Character/ArenaCharacter.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameplayEffect.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/ArenaInventoryManagerComponent.h"
#include "Inventory/ArenaShurikenItemInstance.h"
#include "Inventory/InventoryFragment_GrenadeDef.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "Messages/ArenaInteractionDurationMessage.h"
#include "System/ArenaSystemStatics.h"
#include "TimerManager.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"
#include "Weapon/ArenaReturningShuriken.h"
#include "Weapon/ArenaTacticalGrenade.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaGameplayAbility_GrenadeFire)

UArenaGameplayAbility_GrenadeFire::UArenaGameplayAbility_GrenadeFire(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	ReplicationPolicy = EGameplayAbilityReplicationPolicy::ReplicateYes;
}

UArenaGameplayAbility_GrenadeFire* UArenaGameplayAbility_GrenadeFire::FindSecondary(const APawn* Pawn)
{
	const auto* Character = Cast<AArenaCharacter>(Pawn);
	const auto* ASC = IsValid(Character) ? Character->GetArenaAbilitySystemComponent() : nullptr;
	if (!ASC || ASC->GetAvatarActor() != Pawn)
	{
		return nullptr;
	}

	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (!Spec.PendingRemove && Spec.GetDynamicSpecSourceTags().HasTagExact(ArenaGameplayTags::InputTag_GrenadeSpecial))
		{
			auto* Ability = Cast<UArenaGameplayAbility_GrenadeFire>(Spec.GetPrimaryInstance());
			if (Ability && Ability->CurrentActorInfo && Ability->CurrentSpecHandle == Spec.Handle &&
				Ability->HasGrantedSource(Spec.Handle, ASC->AbilityActorInfo.Get()))
			{
				return Ability;
			}
		}
	}
	return nullptr;
}

FArenaTacticalCommand UArenaGameplayAbility_GrenadeFire::GetTacticalCommand() const
{
	const auto* Item = Cast<UArenaTacticalGrenadeItemInstance>(GetAssociatedItem());
	return Item ? Item->GetCommand() : FArenaTacticalCommand();
}

void UArenaGameplayAbility_GrenadeFire::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
	if (!IsActive())
	{
		ClearCookTimer();
	}
}

void UArenaGameplayAbility_GrenadeFire::OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec)
{
	ClearCookTimer();
	Super::OnRemoveAbility(ActorInfo, Spec);
}

bool UArenaGameplayAbility_GrenadeFire::BuildInputEvent(const FGameplayAbilitySpec& Spec, FGameplayEventData& OutEvent) const
{
	// Never reinterpret a delayed press using the server's new configuration.
	const bool bPrimary = Spec.GetDynamicSpecSourceTags().HasTagExact(ArenaGameplayTags::InputTag_GrenadePrimary);
	OutEvent.EventTag = bPrimary ? ArenaGameplayTags::InputTag_GrenadePrimary : ArenaGameplayTags::InputTag_GrenadeSpecial;
	const auto* Item = Cast<UArenaInventoryItemInstance>(Spec.SourceObject.Get());
	const AController* Controller = IsValid(Item) ? Item->GetTypedOuter<AController>() : nullptr;
	if (Controller)
	{
		OutEvent.Instigator = Controller->GetPawn();
		OutEvent.OptionalObject2 = Item;
		OutEvent.OptionalObject = Item->GetCurrentGrenadeDef();
		if (const auto* Primary = Cast<UArenaShurikenItemInstance>(Item))
		{
			FArenaBladeInput& Input = OutEvent.InstancedEventData.InitializeAs<FArenaBladeInput>();
			static_cast<FArenaBladeCommand&>(Input) = Primary->GetCommand();
			Input.ConfigurationRevision = Item->GetConfigurationRevision();
		}
		else if (const auto* Secondary = Cast<UArenaTacticalGrenadeItemInstance>(Item))
		{
			const FArenaTacticalCommand& Command = Secondary->GetCommand();
			OutEvent.Target = Command.Target.Get();
			FArenaTacticalInput& Input = OutEvent.InstancedEventData.InitializeAs<FArenaTacticalInput>();
			Input.Action = Command.Action;
			Input.Revision = Command.Revision;
			Input.ConfigurationRevision = Item->GetConfigurationRevision();
		}
	}
	return true;
}

bool UArenaGameplayAbility_GrenadeFire::ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayEventData* Payload) const
{
	if (!IsInstantiated() || !ActorInfo || !ActorInfo->AbilitySystemComponent.IsValid() ||
		!Payload || Payload->Instigator != ActorInfo->AvatarActor.Get())
	{
		return false;
	}

	const FGameplayAbilitySpec* Spec = ActorInfo->AbilitySystemComponent->FindAbilitySpecFromHandle(CurrentSpecHandle);
	const auto* Item = Spec ? Cast<UArenaInventoryItemInstance>(Spec->SourceObject.Get()) : nullptr;
	if (!IsValid(Item) || Payload->OptionalObject2 != Item || !HasGrantedSource(CurrentSpecHandle, ActorInfo) ||
		!Payload->OptionalObject || Item->GetCurrentGrenadeDef() != Payload->OptionalObject.Get() ||
		!Item->GetConfigurationRevision() || !Spec->GetDynamicSpecSourceTags().HasTagExact(Payload->EventTag))
	{
		return false;
	}
	if (const auto* Primary = Cast<UArenaShurikenItemInstance>(Item))
	{
		const auto* Requested = Payload->InstancedEventData.GetPtr<FArenaBladeInput>();
		return Payload->EventTag == ArenaGameplayTags::InputTag_GrenadePrimary && Requested && Requested->Action != EArenaBladeAction::Wait &&
			*Requested == Primary->GetCommand() && Requested->ConfigurationRevision == Item->GetConfigurationRevision() &&
			Super::ShouldAbilityRespondToEvent(ActorInfo, Payload);
	}

	const auto* Requested = Payload->InstancedEventData.GetPtr<FArenaTacticalInput>();
	const FArenaTacticalCommand TacticalCommand = GetTacticalCommand();
	const AArenaTacticalGrenade* Target = TacticalCommand.Target.Get();
	if (Payload->EventTag != ArenaGameplayTags::InputTag_GrenadeSpecial || !Requested ||
		Requested->ConfigurationRevision != Item->GetConfigurationRevision() || Requested->Revision != TacticalCommand.Revision ||
		Requested->Action != TacticalCommand.Action || Requested->Action == EArenaTacticalAction::Wait || Payload->Target.Get() != Target)
	{
		return false;
	}
	if (Requested->Action == EArenaTacticalAction::Throw)
	{
		return !Target && Super::ShouldAbilityRespondToEvent(ActorInfo, Payload);
	}

	// Only authority simulates the projectile. The owning client may still be resolving its actor reference.
	return IsValid(Target) && !Target->IsActorBeingDestroyed() &&
		(!ActorInfo->IsNetAuthority() || (Target->GetInstigator() == ActorInfo->AvatarActor.Get() &&
			Target->GetSourceAbilitySystem() == ActorInfo->AbilitySystemComponent.Get() && Target->GetAvailableAction() == Requested->Action)) &&
		Super::ShouldAbilityRespondToEvent(ActorInfo, Payload);
}

void UArenaGameplayAbility_GrenadeFire::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	if (!ShouldAbilityRespondToEvent(ActorInfo, TriggerEventData))
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (IsFollowUp(*TriggerEventData))
	{
		if (ActorInfo->IsNetAuthority())
		{
			PerformFollowUp(*TriggerEventData);
		}
		EndAbility(Handle, ActorInfo, ActivationInfo, false, false);
		return;
	}

	if (ActorInfo->IsNetAuthority())
	{
		if (auto* Primary = Cast<UArenaShurikenItemInstance>(GetAssociatedItem()))
		{
			if (!Primary->BeginBladeVolley())
			{
				EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
				return;
			}
		}
		else
		{
			CastChecked<UArenaTacticalGrenadeItemInstance>(GetAssociatedItem())->BeginThrow();
		}
	}

	bHasReleased = false;
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);
}

bool UArenaGameplayAbility_GrenadeFire::HandleInputCommand(const FGameplayEventData& Input)
{
	if (!IsFollowUp(Input))
	{
		return false;
	}

	// Follow-ups change an existing volley or projectile. The montage may end on either peer first.
	if (CanPerformFollowUp(Input))
	{
		ServerFollowUp(Input);
	}
	return true;
}

bool UArenaGameplayAbility_GrenadeFire::CanPerformFollowUp(const FGameplayEventData& Input) const
{
	return ShouldAbilityRespondToEvent(CurrentActorInfo, &Input) &&
		(IsActive() ? UArenaAbilitySystemComponent::CanUseCombatInput(GetArenaCharacterFromActorInfo()) :
			CanActivateAbility(CurrentSpecHandle, CurrentActorInfo, nullptr, nullptr, nullptr));
}

bool UArenaGameplayAbility_GrenadeFire::IsFollowUp(const FGameplayEventData& Input) const
{
	if (const auto* Blade = Input.InstancedEventData.GetPtr<FArenaBladeInput>())
	{
		return Blade->Action == EArenaBladeAction::Recall || Blade->Action == EArenaBladeAction::Bonus;
	}
	const auto* Tactical = Input.InstancedEventData.GetPtr<FArenaTacticalInput>();
	return Tactical && (Tactical->Action == EArenaTacticalAction::Suspend || Tactical->Action == EArenaTacticalAction::Detonate);
}

void UArenaGameplayAbility_GrenadeFire::ServerFollowUp_Implementation(const FGameplayEventData& Input)
{
	// The montage may have finished before this arrives. Recheck the command without restarting the graph.
	if (IsFollowUp(Input) && CanPerformFollowUp(Input))
	{
		PerformFollowUp(Input);
	}
}

void UArenaGameplayAbility_GrenadeFire::PerformFollowUp(const FGameplayEventData& Input)
{
	if (Input.EventTag == ArenaGameplayTags::InputTag_GrenadePrimary)
	{
		PerformBladeAction(Input);
	}
	else if (AArenaTacticalGrenade* Target = GetTacticalCommand().Target.Get())
	{
		Target->ExecuteAction(Input.InstancedEventData.Get<FArenaTacticalInput>().Action);
	}
}

void UArenaGameplayAbility_GrenadeFire::PerformBladeAction(const FGameplayEventData& Input)
{
	auto* Primary = CastChecked<UArenaShurikenItemInstance>(GetAssociatedItem());
	const EArenaBladeAction Action = Input.InstancedEventData.Get<FArenaBladeCommand>().Action;
	if (Action == EArenaBladeAction::Recall)
	{
		Primary->RecallVolley();
	}
	else if (Action == EArenaBladeAction::Bonus)
	{
		// A catch always grants one base blade, irrespective of the current route or finisher.
		const UInventoryFragment_GrenadeDef* Fragment = Primary->FindFragmentByClass<UInventoryFragment_GrenadeDef>();
		const UArenaGrenadeDefinitionData* Base = Fragment ? Fragment->GetGrenadeDefinitionData() : nullptr;
		if (Base && Base->GrenadeClass && Base->GrenadeSlotCooldownTag == TAG_GrenadeSlot_1 && !Base->Shuriken.bManualRecall)
		{
			Primary->ConsumeBonus();
			AArenaCharacter* Character = GetArenaCharacterFromActorInfo();
			// The sweep starts at the eye to include cover inside the arm's reach.
			const FTransform Start(Character->GetControlRotation(), Character->GetPawnViewLocation());
			UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(this, Start, Base, GetOwningActorFromActorInfo(), Character);
		}
	}
}

bool UArenaGameplayAbility_GrenadeFire::CheckCooldown(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const
{
	const UAbilitySystemComponent* ASC = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
	const FGameplayAbilitySpec* Spec = ASC ? ASC->FindAbilitySpecFromHandle(Handle) : nullptr;
	const auto* Item = Spec ? Cast<UArenaInventoryItemInstance>(Spec->SourceObject.Get()) : nullptr;
	if (!IsValid(Item))
	{
		return false;
	}
	if (const auto* Primary = Cast<UArenaShurikenItemInstance>(Item))
	{
		const EArenaBladeAction Action = Primary->GetCommand().Action;
		if (Action != EArenaBladeAction::Throw)
		{
			return Action == EArenaBladeAction::Recall || Action == EArenaBladeAction::Bonus;
		}
	}

	if (const auto* Secondary = Cast<UArenaTacticalGrenadeItemInstance>(Item))
	{
		const FArenaTacticalCommand& Command = Secondary->GetCommand();
		if (Command.Action != EArenaTacticalAction::Throw)
		{
			return IsValid(Command.Target) && Command.Action != EArenaTacticalAction::Wait;
		}
	}

	const UArenaGrenadeDefinitionData* Definition = GetGrenadeDefinitionData();
	return Definition && Definition->GrenadeSlotCooldownTag.IsValid() && !ASC->HasMatchingGameplayTag(Definition->GrenadeSlotCooldownTag);
}

bool UArenaGameplayAbility_GrenadeFire::CanActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags,
	const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const
{
	return HasGrantedSource(Handle, ActorInfo) && UArenaAbilitySystemComponent::CanUseCombatInput(GetArenaCharacterFromActorInfo()) &&
		Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags);
}

bool UArenaGameplayAbility_GrenadeFire::HasGrantedSource(FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo) const
{
	// A replicated spec can arrive before its source subobjects, or outlive its old avatar.
	const auto* Character = ActorInfo ? Cast<AArenaCharacter>(ActorInfo->AvatarActor.Get()) : nullptr;
	if (!IsInstantiated() || !IsValid(Character) ||
		!ActorInfo->AbilitySystemComponent.IsValid() || ActorInfo->AbilitySystemComponent.Get() != Character->GetAbilitySystemComponent())
	{
		return false;
	}

	const FGameplayAbilitySpec* Spec = ActorInfo->AbilitySystemComponent->FindAbilitySpecFromHandle(Handle);
	const auto* Item = Spec ? Cast<UArenaInventoryItemInstance>(Spec->SourceObject.Get()) : nullptr;
	if (!IsValid(Item) || !Item->GetCurrentGrenadeDef() || Spec->PendingRemove || Spec->GetPrimaryInstance() != this)
	{
		return false;
	}

	const AController* Controller = Character->GetController();
	const auto* Inventory = Controller ? Controller->FindComponentByClass<UArenaInventoryManagerComponent>() : nullptr;
	if (Item->IsA<UArenaShurikenItemInstance>())
	{
		return Inventory && Inventory->IsGrantedItem(Item, TAG_LoadoutType_Grenade_PrimaryGrenade);
	}
	return Inventory && Item->IsA<UArenaTacticalGrenadeItemInstance>() &&
		Inventory->IsGrantedItem(Item, TAG_LoadoutType_Grenade_SecondaryGrenade);
}

bool UArenaGameplayAbility_GrenadeFire::CommitAbilityCooldown(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const bool ForceCooldown, FGameplayTagContainer* OptionalRelevantTags)
{
	const bool bCommitted = Super::CommitAbilityCooldown(Handle, ActorInfo, ActivationInfo, ForceCooldown, OptionalRelevantTags);
	if (bCommitted)
	{
		BroadCastCooldownMessage();
	}
	return bCommitted;
}

void UArenaGameplayAbility_GrenadeFire::ApplyCooldown(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const
{
	const UGameplayEffect* CooldownEffect = GetCooldownGameplayEffect();
	if (CooldownEffect == nullptr)
	{
		UE_LOG(LogArenaAbilitySystem, Error, TEXT("Cannot apply grenade cooldown for %s: cooldown effect is not configured."), *GetPathName());
		return;
	}

	const UArenaGrenadeDefinitionData* GrenadeDefinitionData = GetGrenadeDefinitionData();
	if (GrenadeDefinitionData == nullptr || !GrenadeDefinitionData->GrenadeSlotCooldownTag.IsValid())
	{
		UE_LOG(LogArenaAbilitySystem, Error, TEXT("Cannot apply grenade cooldown for %s: grenade definition or slot cooldown tag is missing."), *GetPathName());
		return;
	}

	FGameplayEffectSpecHandle CooldownSpec = MakeOutgoingGameplayEffectSpec(CooldownEffect->GetClass(), 1.0f);
	if (CooldownSpec.IsValid())
	{
		FGameplayEffectSpec* CooldownSpecPtr = CooldownSpec.Data.Get();
		// The GE grants the shared cooldown marker; only this dynamic slot tag blocks this grenade.
		CooldownSpecPtr->DynamicGrantedTags.AddTag(GrenadeDefinitionData->GrenadeSlotCooldownTag);
		CooldownSpecPtr->SetSetByCallerMagnitude(FGameplayTag::RequestGameplayTag(FName("Cooldown.Grenade")), GrenadeDefinitionData->GrenadeAbilityCooldownTime);
		ApplyGameplayEffectSpecToOwner(Handle, ActorInfo, ActivationInfo, CooldownSpec);
	}
}

void UArenaGameplayAbility_GrenadeFire::TrackCookTimer(FTimerHandle Timer)
{
	if (CookTimer != Timer)
	{
		ClearCookTimer();
		CookTimer = Timer;
	}
}

void UArenaGameplayAbility_GrenadeFire::ClearCookTimer()
{
	if (CookTimer.IsValid() && GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(CookTimer);
	}
}

void UArenaGameplayAbility_GrenadeFire::EndIfAwaitingRelease()
{
	if (IsActive() && CurrentActorInfo->IsNetAuthority() && !bHasReleased)
	{
		EndAbility(CurrentSpecHandle, CurrentActorInfo, CurrentActivationInfo, true, true);
	}
}

AArenaGrenadeBase* UArenaGameplayAbility_GrenadeFire::SpawnGrenade(const FVector SpawnLocation, const FRotator SpawnRotation)
{
	// A delayed montage notify must not throw after the item was revoked or the avatar changed.
	if (!IsActive() || !CurrentActorInfo->IsNetAuthority() || !HasGrantedSource(CurrentSpecHandle, CurrentActorInfo))
	{
		return nullptr;
	}
	const FTransform SpawnTransform = FTransform(SpawnRotation, SpawnLocation);
	AActor* Owner = GetOwningActorFromActorInfo();
	APawn* Instigator = GetArenaCharacterFromActorInfo();
	
	// Only the projectile owns the remaining fuse after release, including during montage blend-out.
	ClearCookTimer();

	const UArenaGrenadeDefinitionData* Definition = GetGrenadeDefinitionData();
	UArenaInventoryItemInstance* Item = GetAssociatedItem();
	AArenaGrenadeBase* Grenade = UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(GetWorld(), SpawnTransform, Definition, Owner, Instigator);
	if (Grenade && !bHasReleased && IsValid(Item))
	{
		bHasReleased = true;
		Item->NotifyGrenadeReleased(Definition->GrenadeSlotCooldownTag);
	}
	if (auto* Blade = Cast<AArenaReturningShuriken>(Grenade))
	{
		if (auto* Primary = Cast<UArenaShurikenItemInstance>(GetAssociatedItem()))
		{
			Primary->TrackShuriken(Blade);
		}
	}
	else if (auto* Tactical = Cast<AArenaTacticalGrenade>(Grenade))
	{
		if (auto* Secondary = Cast<UArenaTacticalGrenadeItemInstance>(GetAssociatedItem()))
		{
			Secondary->TrackGrenade(Tactical);
		}
	}
	return Grenade;
}

void UArenaGameplayAbility_GrenadeFire::BroadCastCooldownMessage()
{
	const UArenaGrenadeDefinitionData* GrenadeDefinitionData = GetGrenadeDefinitionData();
	if (!GrenadeDefinitionData || !UGameplayMessageSubsystem::HasInstance(this))
	{
		return;
	}
	UGameplayMessageSubsystem& MessageSubsystem = UGameplayMessageSubsystem::Get(GetWorld());
	FArenaInteractionDurationMessage Message;
	Message.Duration = GrenadeDefinitionData->GrenadeAbilityCooldownTime;
	Message.CooldownTag = GrenadeDefinitionData->GrenadeSlotCooldownTag;
	Message.Instigator = GetArenaCharacterFromActorInfo();
	MessageSubsystem.BroadcastMessage(ArenaGameplayTags::Ability_Grenade_Duration_Message, Message);
}
