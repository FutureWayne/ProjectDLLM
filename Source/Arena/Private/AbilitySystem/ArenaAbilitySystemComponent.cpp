// Fill out your copyright notice in the Description page of Project Settings.


#include "AbilitySystem/ArenaAbilitySystemComponent.h"

#include "AbilitySystem/ArenaGameplayAbility.h"
#include "AbilitySystem/ArenaGlobalAbilitySystem.h"
#include "ArenaGameplayTags.h"
#include "ArenaLogChannels.h"
#include "Character/ArenaCharacter.h"
#include "Character/ArenaHealthComponent.h"
#include "Engine/World.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameState/ArenaGameState.h"
#include "TimerManager.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaAbilitySystemComponent)

UE_DEFINE_GAMEPLAY_TAG(TAG_Gameplay_AbilityInputBlocked, "Gameplay.AbilityInputBlocked");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Input_ShowScoreboard, "InputTag.ShowScoreboard");

UArenaAbilitySystemComponent::UArenaAbilitySystemComponent(const FObjectInitializer& ObjectInitializer)
{
	InputPressedSpecHandles.Reset();
	InputReleasedSpecHandles.Reset();
	InputHeldSpecHandles.Reset();

	FMemory::Memset(ActivationGroupCounts, 0, sizeof(ActivationGroupCounts));
}

void UArenaAbilitySystemComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* World = GetWorld())
	{
		for (auto& Entry : PendingStartTimers)
		{
			World->GetTimerManager().ClearTimer(Entry.Value);
		}
	}
	PendingStartTimers.Reset();
	if (UArenaGlobalAbilitySystem* GlobalAbilitySystem = UWorld::GetSubsystem<UArenaGlobalAbilitySystem>(GetWorld()))
	{
		GlobalAbilitySystem->UnregisterASC(this);
	}
	
	Super::EndPlay(EndPlayReason);
}

void UArenaAbilitySystemComponent::OnUnregister()
{
	const AActor* Owner = GetOwner();
	const UWorld* World = GetWorld();
	const bool bIsPlayer = Owner && (Owner->IsA<APlayerState>() || Owner->IsA<APlayerController>());
	// Actor::Rename temporarily unregisters retained players while moving them between worlds.
	// Destroying their ability subobjects here can invalidate client RPCs already in flight (UE-193041).
	const bool bIsTravelReregister = bIsPlayer && HasBegunPlay() && Owner->HasActorBegunPlay() &&
		!Owner->IsActorBeingDestroyed() && World && World->IsInSeamlessTravel();
	TGuardValue<bool> PreserveState(bPreserveActiveStateOnUnregister, bIsTravelReregister);
	Super::OnUnregister();
}

void UArenaAbilitySystemComponent::DestroyActiveState()
{
	if (!bPreserveActiveStateOnUnregister)
	{
		Super::DestroyActiveState();
	}
}

void UArenaAbilitySystemComponent::InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor)
{
	FGameplayAbilityActorInfo* ActorInfo = AbilityActorInfo.Get();
	check(ActorInfo);
	check(InOwnerActor);

	const bool bHasNewPawnAvatar = Cast<APawn>(InAvatarActor) && (InAvatarActor != ActorInfo->AvatarActor.Get());
	
	Super::InitAbilityActorInfo(InOwnerActor, InAvatarActor);

	if (bHasNewPawnAvatar)
	{
		// Notify all abilities that a new pawn avatar has been set
		for (const FGameplayAbilitySpec& AbilitySpec : ActivatableAbilities.Items)
		{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
			ensureMsgf(AbilitySpec.Ability && AbilitySpec.Ability->GetInstancingPolicy() != EGameplayAbilityInstancingPolicy::NonInstanced, TEXT("InitAbilityActorInfo: All Abilities should be Instanced (NonInstanced is being deprecated due to usability issues)."));
PRAGMA_ENABLE_DEPRECATION_WARNINGS

			TArray<UGameplayAbility*> Instances = AbilitySpec.GetAbilityInstances();
			for (UGameplayAbility* AbilityInstance : Instances)
			{
				UArenaGameplayAbility* ArenaAbilityInstance = CastChecked<UArenaGameplayAbility>(AbilityInstance);
				ArenaAbilityInstance->OnPawnAvatarSet();
			}
		}

		// Register with the global system once we actually have a pawn avatar. We wait until this time since some globally-applied effects may require an avatar.
		if (UArenaGlobalAbilitySystem* GlobalAbilitySystem = UWorld::GetSubsystem<UArenaGlobalAbilitySystem>(GetWorld()))
		{
			GlobalAbilitySystem->RegisterASC(this);
		}

		TryActivateAbilitiesOnSpawn();
	}
}

void UArenaAbilitySystemComponent::OnGiveAbility(FGameplayAbilitySpec& Spec)
{
	// GiveAbility marks the spec after this callback. An on-spawn activation can open the owner's
	// actor channel inside the callback, while the first spec still looks like an empty fast array.
	const auto* Ability = Cast<UArenaGameplayAbility>(Spec.Ability);
	if (IsOwnerActorAuthoritative() && Spec.ReplicationID == INDEX_NONE && Ability &&
		Ability->GetActivationPolicy() == EArenaAbilityActivationPolicy::OnSpawn &&
		Ability->GetNetExecutionPolicy() == EGameplayAbilityNetExecutionPolicy::ServerInitiated)
	{
		ActivatableAbilities.MarkItemDirty(Spec);
	}
	Super::OnGiveAbility(Spec);
}

void UArenaAbilitySystemComponent::OnRep_ActivateAbilities()
{
	// An unrelated fast array delta can arrive between a start RPC and its spec. GAS would spend
	// its only retry on that delta. Keep plain server starts pending, never inputs or gameplay events.
	TArray<FPendingAbilityInfo, TInlineAllocator<2>> Waiting;
	UWorld* World = GetWorld();
	if (World && !PendingServerActivatedAbilities.IsEmpty())
	{
		PendingServerActivatedAbilities.RemoveAll([this, World, &Waiting](const FPendingAbilityInfo& Pending)
		{
			if (!Pending.bPartiallyActivated || !Pending.PredictionKey.IsServerInitiatedKey() || Pending.TriggerEventData.EventTag.IsValid())
			{
				return false;
			}
			const FServerStart Start(Pending.Handle, Pending.PredictionKey);
			if (FindAbilitySpecFromHandle(Pending.Handle))
			{
				ClearPendingStartTimer(Start);
				return false;
			}

			// Match GAS's retry interval for an unresolved class, independently for each confirmation.
			if (!PendingStartTimers.Contains(Start))
			{
				FTimerDelegate Retry = FTimerDelegate::CreateUObject(this, &ThisClass::RetryPendingStart, Start);
				World->GetTimerManager().SetTimer(PendingStartTimers.Add(Start), Retry, 0.5f, false);
			}
			Waiting.Add(Pending);
			return true;
		});
	}
	Super::OnRep_ActivateAbilities();
	PendingServerActivatedAbilities.Append(MoveTemp(Waiting));

	// Owner-only commands may have arrived before the spec or its item reference.
	OnCombatActionChanged.Broadcast();
}

void UArenaAbilitySystemComponent::ClearPendingStartTimer(const FServerStart& Start)
{
	FTimerHandle Timer;
	if (PendingStartTimers.RemoveAndCopyValue(Start, Timer) && GetWorld())
	{
		GetWorld()->GetTimerManager().ClearTimer(Timer);
	}
}

void UArenaAbilitySystemComponent::RetryPendingStart(FServerStart Start)
{
	PendingStartTimers.Remove(Start);
	const int32 Index = PendingServerActivatedAbilities.IndexOfByPredicate([&Start](const FPendingAbilityInfo& Pending)
	{
		return Pending.Handle == Start.Key && Pending.PredictionKey == Start.Value;
	});
	if (Index != INDEX_NONE)
	{
		// Only this request has timed out. Let GAS perform its normal last attempt and report failures.
		TArray<FPendingAbilityInfo> Others = MoveTemp(PendingServerActivatedAbilities);
		PendingServerActivatedAbilities.Add(MoveTemp(Others[Index]));
		Others.RemoveAt(Index);
		Super::OnRep_ActivateAbilities();
		PendingServerActivatedAbilities.Append(MoveTemp(Others));
	}
}

void UArenaAbilitySystemComponent::ForgetPendingStart(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActivationInfo& ActivationInfo)
{
	const FPredictionKey& Key = ActivationInfo.GetActivationPredictionKey();
	if (!Key.IsServerInitiatedKey())
	{
		return;
	}
	ClearPendingStartTimer(FServerStart(Handle, Key));
	const int32 Removed = PendingServerActivatedAbilities.RemoveAll([Handle, &Key](const FPendingAbilityInfo& Pending)
	{
		return Pending.bPartiallyActivated && !Pending.TriggerEventData.EventTag.IsValid() &&
			Pending.Handle == Handle && Pending.PredictionKey == Key;
	});
	if (Removed > 0)
	{
		UE_LOG(LogArenaAbilitySystem, Verbose, TEXT("Server ended pending start %s for %s before replication"), *Key.ToString(), *Handle.ToString());
	}
}

void UArenaAbilitySystemComponent::ClientEndAbility_Implementation(FGameplayAbilitySpecHandle Handle, FGameplayAbilityActivationInfo ActivationInfo)
{
	ForgetPendingStart(Handle, ActivationInfo);
	Super::ClientEndAbility_Implementation(Handle, ActivationInfo);
}

void UArenaAbilitySystemComponent::ClientCancelAbility_Implementation(FGameplayAbilitySpecHandle Handle, FGameplayAbilityActivationInfo ActivationInfo)
{
	ForgetPendingStart(Handle, ActivationInfo);
	Super::ClientCancelAbility_Implementation(Handle, ActivationInfo);
}

void UArenaAbilitySystemComponent::TryActivateAbilitiesOnSpawn()
{
	ABILITYLIST_SCOPE_LOCK();
	for (const FGameplayAbilitySpec& AbilitySpec : ActivatableAbilities.Items)
	{
		if (const UArenaGameplayAbility* ArenaAbilityCDO = Cast<UArenaGameplayAbility>(AbilitySpec.Ability))
		{
			ArenaAbilityCDO->TryActivateAbilityOnSpawn(AbilityActorInfo.Get(), AbilitySpec);
		}
	}
}

void UArenaAbilitySystemComponent::AbilityInputTagPressed(const FGameplayTag& InputTag)
{
	if (!InputTag.IsValid())
	{
		return;
	}

	// Do not queue a held attack across the opening of the spawn gates.
	const AArenaGameState* Game = GetWorld() ? GetWorld()->GetGameState<AArenaGameState>() : nullptr;
	if (Game && Game->IsPreparingForMatch() && UInventoryFragment_LoadoutItemData::IsCombatInput(InputTag))
	{
		return;
	}

	for (const FGameplayAbilitySpec& AbilitySpec : GetActivatableAbilities())
	{
		if (AbilitySpec.Ability && AbilitySpec.GetDynamicSpecSourceTags().HasTagExact(InputTag))
		{
			// An action or its target can change before PostProcessInput drains this frame's presses.
			const auto* Ability = Cast<UArenaGameplayAbility>(AbilitySpec.Ability);
			FGameplayEventData Input;
			if (Ability && !PressedInputs.Contains(AbilitySpec.Handle) && Ability->BuildInputEvent(AbilitySpec, Input))
			{
				PressedInputs.Add(AbilitySpec.Handle, MoveTemp(Input));
			}
			InputPressedSpecHandles.AddUnique(AbilitySpec.Handle);
			InputHeldSpecHandles.AddUnique(AbilitySpec.Handle);
		}
	}
}

void UArenaAbilitySystemComponent::AbilityInputTagReleased(const FGameplayTag& InputTag)
{
	if (!InputTag.IsValid())
	{
		return;
	}

	for (const FGameplayAbilitySpec& AbilitySpec : GetActivatableAbilities())
	{
		if (AbilitySpec.Ability && AbilitySpec.GetDynamicSpecSourceTags().HasTagExact(InputTag))
		{
			InputReleasedSpecHandles.AddUnique(AbilitySpec.Handle);
			InputHeldSpecHandles.Remove(AbilitySpec.Handle);
		}
	}
}

bool UArenaAbilitySystemComponent::IsAbilityInputActive(const FGameplayTag& InputTag) const
{
	for (const FGameplayAbilitySpecHandle& SpecHandle : InputHeldSpecHandles)
	{
		const FGameplayAbilitySpec* Spec = FindAbilitySpecFromHandle(SpecHandle);
		if (Spec && Spec->IsActive() && Spec->GetDynamicSpecSourceTags().HasTagExact(InputTag))
		{
			return true;
		}
	}

	return false;
}

bool UArenaAbilitySystemComponent::CanUsePlayerInput(const APawn* Pawn)
{
	const AArenaCharacter* Character = Cast<AArenaCharacter>(Pawn);
	const AController* Controller = IsValid(Character) ? Character->GetController() : nullptr;
	const UArenaAbilitySystemComponent* ASC = Character ? Character->GetArenaAbilitySystemComponent() : nullptr;
	const UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Character);
	const UWorld* World = Character ? Character->GetWorld() : nullptr;
	const AArenaGameState* Game = World ? World->GetGameState<AArenaGameState>() : nullptr;

	return IsValid(Controller) && Controller->GetPawn() == Pawn && Pawn->GetPlayerState() &&
		Pawn->GetPlayerState() == Controller->PlayerState && ASC && ASC->GetOwnerActor() == Pawn->GetPlayerState() &&
		ASC->GetAvatarActor() == Pawn && Health && !Health->IsDeadOrDying() && Health->GetHealth() > 0.0f &&
		!ASC->HasMatchingGameplayTag(TAG_Gameplay_AbilityInputBlocked) && World && !World->IsInSeamlessTravel() &&
		(!Game || (!Game->GetMatchFinaleData().bActive && Game->GetMatchFinaleStage() == EArenaMatchFinaleStage::None));
}

bool UArenaAbilitySystemComponent::CanUseCombatInput(const APawn* Pawn)
{
	if (!CanUsePlayerInput(Pawn))
	{
		return false;
	}
	const auto* ASC = CastChecked<AArenaCharacter>(Pawn)->GetArenaAbilitySystemComponent();
	const AArenaGameState* Game = Pawn->GetWorld()->GetGameState<AArenaGameState>();
	return (!Game || !Game->IsPreparingForMatch()) && !ASC->HasMatchingGameplayTag(ArenaGameplayTags::Gameplay_CombatInputBlocked);
}

bool UArenaAbilitySystemComponent::IsUsingItemAbility() const
{
	return GetActivatableAbilities().ContainsByPredicate([](const FGameplayAbilitySpec& Spec)
	{
		const UObject* Source = Spec.SourceObject.Get();
		return Spec.IsActive() && Source && Source->IsA<UArenaInventoryItemInstance>();
	});
}

void UArenaAbilitySystemComponent::ProcessAbilityInput(float DeltaTime, bool bGamePaused, bool bChatOpen)
{
	if (HasMatchingGameplayTag(TAG_Gameplay_AbilityInputBlocked))
	{
		ClearAbilityInput();
		return;
	}

	static TArray<FGameplayAbilitySpecHandle> AbilitiesToActivate;
	AbilitiesToActivate.Reset();

	const AArenaGameState* GameState = GetWorld() ? GetWorld()->GetGameState<AArenaGameState>() : nullptr;
	if (bChatOpen || (GameState && GameState->IsMatchFinaleGameplayInputBlocked()))
	{
		// The finale keeps scoreboard input. Chat owns all keys, including Tab.
		for (const FGameplayAbilitySpec& Spec : GetActivatableAbilities())
		{
			if (bChatOpen || !Spec.GetDynamicSpecSourceTags().HasTagExact(TAG_Input_ShowScoreboard))
			{
				InputPressedSpecHandles.Remove(Spec.Handle);
				InputHeldSpecHandles.Remove(Spec.Handle);
				if (Spec.InputPressed)
				{
					InputReleasedSpecHandles.AddUnique(Spec.Handle);
				}
			}
		}
	}

	//
	// Process all abilities that activate when the input is held.
	//
	for (const FGameplayAbilitySpecHandle& SpecHandle : InputHeldSpecHandles)
	{
		if (const FGameplayAbilitySpec* Spec = FindAbilitySpecFromHandle(SpecHandle))
		{
			if (Spec->Ability && !Spec->IsActive())
			{
				const UArenaGameplayAbility* ArenaAbilityCDO = Cast<UArenaGameplayAbility>(Spec->Ability);
				if (ArenaAbilityCDO && ArenaAbilityCDO->GetActivationPolicy() == EArenaAbilityActivationPolicy::WhileInputActive)
				{
					AbilitiesToActivate.Add(SpecHandle);
				}
			}
		}
	}

	//
	// Process all abilities that had their input pressed this frame.
	//
	for (const FGameplayAbilitySpecHandle& SpecHandle : InputPressedSpecHandles)
	{
		if (FGameplayAbilitySpec* Spec = FindAbilitySpecFromHandle(SpecHandle))
		{
			if (Spec->Ability)
			{
				Spec->InputPressed = true;

				if (const FGameplayEventData* Input = PressedInputs.Find(SpecHandle))
				{
					auto* Instance = Cast<UArenaGameplayAbility>(Spec->GetPrimaryInstance());
					if (Instance && Instance->HandleInputCommand(*Input))
					{
						continue;
					}
				}

				if (Spec->IsActive())
				{
					AbilitySpecInputPressed(*Spec);
				}
				else
				{
					const UArenaGameplayAbility* ArenaAbilityCDO = Cast<UArenaGameplayAbility>(Spec->Ability);
					if (ArenaAbilityCDO && ArenaAbilityCDO->GetActivationPolicy() == EArenaAbilityActivationPolicy::OnInputTriggered)
					{
						AbilitiesToActivate.Add(SpecHandle);
					}
				}
			}
		}
	}

	//
	// Try to activate all the abilities that are from presses and holds.
	// We do it all at once so that held inputs don't activate the ability
	// and then also send an input event to the ability because of the press.
	//
	for (const FGameplayAbilitySpecHandle& AbilitySpecHandle : AbilitiesToActivate)
	{
		const FGameplayAbilitySpec* Spec = FindAbilitySpecFromHandle(AbilitySpecHandle);
		const UArenaGameplayAbility* Ability = Spec ? Cast<UArenaGameplayAbility>(Spec->Ability) : nullptr;
		FGameplayEventData HeldInput;
		const FGameplayEventData* Input = PressedInputs.Find(AbilitySpecHandle);
		if (!Input && Ability && Ability->GetActivationPolicy() == EArenaAbilityActivationPolicy::WhileInputActive &&
			Ability->BuildInputEvent(*Spec, HeldInput))
		{
			Input = &HeldInput;
		}
		if (Input)
		{
			TriggerAbilityFromGameplayEvent(AbilitySpecHandle, AbilityActorInfo.Get(), Input->EventTag, Input, *this);
		}
		else
		{
			TryActivateAbility(AbilitySpecHandle);
		}
	}

	//
	// Process all abilities that had their input released this frame.
	//
	for (const FGameplayAbilitySpecHandle& SpecHandle : InputReleasedSpecHandles)
	{
		if (FGameplayAbilitySpec* AbilitySpec = FindAbilitySpecFromHandle(SpecHandle))
		{
			if (AbilitySpec->Ability)
			{
				AbilitySpec->InputPressed = false;

				if (AbilitySpec->IsActive())
				{
					// Ability is active so pass along the input event.
					AbilitySpecInputReleased(*AbilitySpec);
				}
			}
		}
	}

	//
	// Clear the cached ability handles.
	//
	PressedInputs.Reset();
	InputPressedSpecHandles.Reset();
	InputReleasedSpecHandles.Reset();
}

void UArenaAbilitySystemComponent::ClearAbilityInput()
{
	PressedInputs.Reset();
	InputPressedSpecHandles.Reset();
	InputReleasedSpecHandles.Reset();
	InputHeldSpecHandles.Reset();
}

void UArenaAbilitySystemComponent::CancelAbilitiesByFunc(const TShouldCancelAbilityFunc& ShouldCancelFunc,
                                                         bool bReplicateCancelAbility)
{
	for (const FGameplayAbilitySpec& AbilitySpec : ActivatableAbilities.Items)
	{
		if (!AbilitySpec.IsActive())
		{
			continue;
		}

		UArenaGameplayAbility* ArenaAbilityCDO = Cast<UArenaGameplayAbility>(AbilitySpec.Ability);
		if (!ArenaAbilityCDO)
		{
			UE_LOG(LogTemp, Warning, TEXT("CancelAbilitiesByFunc: Non-ArenaGameplayAbility %s was Granted to ASC. Skipping."), *AbilitySpec.Ability.GetName());
			continue;
		}

PRAGMA_DISABLE_DEPRECATION_WARNINGS
		ensureMsgf(AbilitySpec.Ability->GetInstancingPolicy() != EGameplayAbilityInstancingPolicy::NonInstanced, TEXT("CancelAbilitiesByFunc: All Abilities should be Instanced (NonInstanced is being deprecated due to usability issues)."));
PRAGMA_ENABLE_DEPRECATION_WARNINGS
			
		// Cancel all the spawned instances.
		TArray<UGameplayAbility*> Instances = AbilitySpec.GetAbilityInstances();
		for (UGameplayAbility* AbilityInstance : Instances)
		{
			UArenaGameplayAbility* ArenaAbilityInstance = CastChecked<UArenaGameplayAbility>(AbilityInstance);

			if (ShouldCancelFunc(ArenaAbilityInstance, AbilitySpec.Handle))
			{
				if (ArenaAbilityInstance->CanBeCanceled())
				{
					ArenaAbilityInstance->CancelAbility(AbilitySpec.Handle, AbilityActorInfo.Get(), ArenaAbilityInstance->GetCurrentActivationInfo(), bReplicateCancelAbility);
				}
				else
				{
					UE_LOG(LogTemp, Error, TEXT("CancelAbilitiesByFunc: Can't cancel ability [%s] because CanBeCanceled is false."), *ArenaAbilityInstance->GetName());
				}
			}
		}
	}
}

bool UArenaAbilitySystemComponent::IsActivationGroupBlocked(EArenaAbilityActivationGroup Group) const
{
	bool bBlocked = false;

	switch (Group)
	{
		case EArenaAbilityActivationGroup::Independent:
			// Independent abilities are never blocked.
			bBlocked = false;
			break;

		case EArenaAbilityActivationGroup::Exclusive_Replaceable:
		case EArenaAbilityActivationGroup::Exclusive_Blocking:
			bBlocked = ActivationGroupCounts[static_cast<uint8>(EArenaAbilityActivationGroup::Exclusive_Blocking)] > 0;
			break;

		default:
			checkf(false, TEXT("IsActivationGroupBlocked: Invalid ActivationGroup [%d]\n"), static_cast<uint8>(Group));
			break;
	}

	return bBlocked;
}

void UArenaAbilitySystemComponent::AddAbilityToActivationGroup(EArenaAbilityActivationGroup Group,
	UArenaGameplayAbility* ArenaAbility)
{
	check(ArenaAbility);
	check(ActivationGroupCounts[static_cast<uint8>(Group)] < INT32_MAX);

	ActivationGroupCounts[static_cast<uint8>(Group)]++;

	constexpr bool bReplicateCancelAbility = false;
	switch (Group)
	{
		case EArenaAbilityActivationGroup::Independent:
			// Independent abilities do not cancel any other abilities.
			break;

		case EArenaAbilityActivationGroup::Exclusive_Replaceable:
		case EArenaAbilityActivationGroup::Exclusive_Blocking:
			CancelActivationGroupAbilities(EArenaAbilityActivationGroup::Exclusive_Replaceable, ArenaAbility, bReplicateCancelAbility);
			break;

		default:
			checkf(false, TEXT("AddAbilityToActivationGroup: Invalid ActivationGroup [%d]\n"), static_cast<uint8>(Group));
			break;
	}

	const int32 ExclusiveCount = ActivationGroupCounts[static_cast<uint8>(EArenaAbilityActivationGroup::Exclusive_Blocking)] + ActivationGroupCounts[static_cast<uint8>(EArenaAbilityActivationGroup::Exclusive_Replaceable)];
	if (ExclusiveCount > 1)
	{
		UE_LOG(LogTemp, Error, TEXT("AddAbilityToActivationGroup: Multiple exclusive abilities are running."));
	}
}

void UArenaAbilitySystemComponent::RemoveAbilityFromActivationGroup(EArenaAbilityActivationGroup Group,
                                                                    const UArenaGameplayAbility* ArenaAbility)
{
	check(ArenaAbility);
	check(ActivationGroupCounts[static_cast<uint8>(Group)] > 0);

	ActivationGroupCounts[static_cast<uint8>(Group)]--;
}

void UArenaAbilitySystemComponent::CancelActivationGroupAbilities(EArenaAbilityActivationGroup Group,
	UArenaGameplayAbility* IgnoreArenaAbility, bool bReplicateCancelAbility)
{
	auto ShouldCancelFunc = [this, Group, IgnoreArenaAbility](const UArenaGameplayAbility* ArenaAbility, FGameplayAbilitySpecHandle Handle)
	{
		return ((ArenaAbility != IgnoreArenaAbility) && (ArenaAbility->GetActivationGroup() == Group));
	};

	CancelAbilitiesByFunc(ShouldCancelFunc, bReplicateCancelAbility);
}

void UArenaAbilitySystemComponent::NotifyAbilityActivated(const FGameplayAbilitySpecHandle Handle,
	UGameplayAbility* Ability)
{
	Super::NotifyAbilityActivated(Handle, Ability);

	if (UArenaGameplayAbility* ArenaAbility = Cast<UArenaGameplayAbility>(Ability))
	{
		AddAbilityToActivationGroup(ArenaAbility->GetActivationGroup(), ArenaAbility);
	}
}


void UArenaAbilitySystemComponent::NotifyAbilityEnded(FGameplayAbilitySpecHandle Handle, UGameplayAbility* Ability,
	bool bWasCancelled)
{
	Super::NotifyAbilityEnded(Handle, Ability, bWasCancelled);

	if (UArenaGameplayAbility* ArenaAbility = Cast<UArenaGameplayAbility>(Ability))
	{
		RemoveAbilityFromActivationGroup(ArenaAbility->GetActivationGroup(), ArenaAbility);
	}
}

void UArenaAbilitySystemComponent::AbilitySpecInputPressed(FGameplayAbilitySpec& Spec)
{
	Super::AbilitySpecInputPressed(Spec);
	
	if (Spec.IsActive())
	{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
		const UGameplayAbility* Instance = Spec.GetPrimaryInstance();
		FPredictionKey OriginalPredictionKey = Instance ? Instance->GetCurrentActivationInfo().GetActivationPredictionKey() : Spec.ActivationInfo.GetActivationPredictionKey();
PRAGMA_ENABLE_DEPRECATION_WARNINGS
		
		// Invoke the InputPressed event. This is not replicated here. If someone is listening, they may replicate the InputPressed event to the server.
		InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputPressed, Spec.Handle, OriginalPredictionKey);
	}
}

void UArenaAbilitySystemComponent::AbilitySpecInputReleased(FGameplayAbilitySpec& Spec)
{
	Super::AbilitySpecInputReleased(Spec);

	if (Spec.IsActive())
	{
PRAGMA_DISABLE_DEPRECATION_WARNINGS
		const UGameplayAbility* Instance = Spec.GetPrimaryInstance();
		FPredictionKey OriginalPredictionKey = Instance ? Instance->GetCurrentActivationInfo().GetActivationPredictionKey() : Spec.ActivationInfo.GetActivationPredictionKey();
PRAGMA_ENABLE_DEPRECATION_WARNINGS
		
		// Invoke the InputReleased event. This is not replicated here. If someone is listening, they may replicate the InputPressed event to the server.
		InvokeReplicatedEvent(EAbilityGenericReplicatedEvent::InputReleased, Spec.Handle, OriginalPredictionKey);
	}
}
