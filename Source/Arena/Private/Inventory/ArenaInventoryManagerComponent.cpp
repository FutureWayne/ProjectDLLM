// Copyright Ludens Studio. All Rights Reserved.


#include "Inventory/ArenaInventoryManagerComponent.h"

#include "AbilitySystemGlobals.h"
#include "AbilitySystem/ArenaAbilitySet.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/ArenaGameplayAbility.h"
#include "ArenaLogChannels.h"
#include "Inventory/InventoryFragment_EquippableItem.h"
#include "Equipment/ArenaEquipmentManagerComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "GameplayAbilitySpec.h"
#include "Inventory/ArenaItemGrant.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "Player/ArenaPlayerState.h"
#include "NativeGameplayTags.h"
#include "Engine/ActorChannel.h"
#include "Engine/EngineTypes.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Net/UnrealNetwork.h"
#include "Misc/ScopeExit.h"
#include "Templates/UnrealTemplate.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaInventoryManagerComponent)

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_Arena_Inventory_Message_StackChanged, "Arena.Inventory.Message.StackChanged");

//////////////////////////////////////////////////////////////////////
// FArenaInventoryEntry

FString FArenaInventoryEntry::GetDebugString() const
{
	TSubclassOf<UArenaInventoryItemDefinition> ItemDef;
	if (Instance != nullptr)
	{
		ItemDef = Instance->GetItemDef();
	}

	return FString::Printf(TEXT("%s (%d x %s)"), *GetNameSafe(Instance), StackCount, *GetNameSafe(ItemDef));
}

//////////////////////////////////////////////////////////////////////
// FArenaInventoryList

TArray<UArenaInventoryItemInstance*> FArenaInventoryList::GetAllItems() const
{
	TArray<UArenaInventoryItemInstance*> Results;
	Results.Reserve(Entries.Num());
	for (const FArenaInventoryEntry& Entry : Entries)
	{
		if (Entry.Instance != nullptr)
		{
			Results.Add(Entry.Instance);
		}
	}

	return Results;
}

void FArenaInventoryList::PreReplicatedRemove(const TArrayView<int32> RemovedIndices, int32 FinalSize)
{
	for (int32 Index : RemovedIndices)
	{
		PendingRemovals.Add(Entries[Index]);
	}
}

void FArenaInventoryList::PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters)
{
	for (const FArenaInventoryEntry& Stack : PendingRemovals)
	{
		BroadcastChangeMessage(Stack.Instance, Stack.StackCount, 0);
	}
	PendingRemovals.Reset();
	if (const auto* Inventory = Cast<UArenaInventoryManagerComponent>(OwnerComponent))
	{
		Inventory->NotifyCombatActionChanged();
	}
}

void FArenaInventoryList::PostReplicatedAdd(const TArrayView<int32> AddedIndices, int32 FinalSize)
{
	for (int32 Index : AddedIndices)
	{
		FArenaInventoryEntry& Stack = Entries[Index];
		BroadcastChangeMessage(Stack.Instance, /*OldCount=*/0, /*NewCount=*/Stack.StackCount);
		Stack.LastObserverCount = Stack.StackCount;
	}
}

void FArenaInventoryList::PostReplicatedChange(const TArrayView<int32> ChangedIndices, int32 FinalSize)
{
	for (int32 Index : ChangedIndices)
	{
		FArenaInventoryEntry& Stack = Entries[Index];
		check(Stack.LastObserverCount != INDEX_NONE);
		BroadcastChangeMessage(Stack.Instance, /*OldCount=*/Stack.LastObserverCount, /*NewCount=*/Stack.StackCount);
		Stack.LastObserverCount = Stack.StackCount;
	}
}

void FArenaInventoryList::BroadcastChangeMessage(UArenaInventoryItemInstance* Item, int32 OldCount, int32 NewCount) const
{
	if (!OwnerComponent || !UGameplayMessageSubsystem::HasInstance(OwnerComponent))
	{
		return;
	}

	FArenaInventoryChangeMessage Message;
	Message.InventoryOwner = OwnerComponent;
	Message.Instance = Item;
	Message.NewCount = NewCount;
	Message.Delta = NewCount - OldCount;

	UGameplayMessageSubsystem& MessageSystem = UGameplayMessageSubsystem::Get(OwnerComponent->GetWorld());
	MessageSystem.BroadcastMessage(TAG_Arena_Inventory_Message_StackChanged, Message);
}

//////////////////////////////////////////////////////////////////////
// UArenaInventoryManagerComponent

UArenaInventoryManagerComponent::UArenaInventoryManagerComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
	, InventoryList(this)
{
	SetIsReplicatedByDefault(true);

	bReplicateUsingRegisteredSubObjectList = true;
}

void UArenaInventoryManagerComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME_CONDITION(ThisClass, InventoryList, COND_OwnerOnly);
}

bool UArenaInventoryManagerComponent::CanAddItemDefinition(const TSubclassOf<UArenaInventoryItemDefinition>& ItemDef,
	const int32 StackCount) const
{
	FArenaLoadoutChange Change;
	Change.Definition = ItemDef;
	Change.StackCount = StackCount;
	FArenaItemGrant Grant;
	return !bApplyingLoadout && ValidateChange(Change, Grant);
}

UArenaInventoryItemInstance* UArenaInventoryManagerComponent::AddItemDefinition(
	const TSubclassOf<UArenaInventoryItemDefinition>& ItemDef, const int32 StackCount)
{
	FArenaLoadoutChange Change;
	Change.Definition = ItemDef;
	Change.StackCount = StackCount;
	return ApplyLoadoutChanges(MakeArrayView(&Change, 1)) ? Change.Item : nullptr;
}

UArenaInventoryItemInstance* UArenaInventoryManagerComponent::TryGrantItem(
	TSubclassOf<UArenaInventoryItemDefinition> Definition, FGameplayTag ExpectedSlot)
{
	FArenaLoadoutChange Change;
	Change.Definition = Definition;
	Change.Slot = ExpectedSlot;
	return ApplyLoadoutChanges(MakeArrayView(&Change, 1)) ? Change.Item : nullptr;
}

void UArenaInventoryManagerComponent::AddItemInstance(UArenaInventoryItemInstance* ItemInstance, const int32 StackCount)
{
	if (IsValid(ItemInstance))
	{
		FArenaLoadoutChange Change;
		Change.Definition = ItemInstance->GetItemDef();
		Change.StackCount = StackCount;
		Change.Item = ItemInstance;
		ApplyLoadoutChanges(MakeArrayView(&Change, 1));
	}
}

const UArenaAbilitySystemComponent* UArenaInventoryManagerComponent::GetCurrentAbilitySystem() const
{
	const auto* Player = Cast<APlayerController>(GetOwner());
	const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
	const auto* State = IsValid(Pawn) ? Pawn->GetPlayerState<AArenaPlayerState>() : nullptr;
	const auto* ASC = IsValid(State) ? State->GetArenaAbilitySystemComponent() : nullptr;
	if (!IsValid(ASC) || ASC->GetOwnerActor() != State || ASC->GetAvatarActor() != Pawn ||
		Pawn->GetController() != Player || Player->PlayerState != State ||
		UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn) != ASC ||
		(Player->HasAuthority() && (ActivePawn.Get() != Pawn || !Pawn->HasAuthority())))
	{
		return nullptr;
	}
	return ASC;
}

bool UArenaInventoryManagerComponent::ValidateChange(const FArenaLoadoutChange& Change, FArenaItemGrant& Grant) const
{
	if (!GetOwner() || !GetOwner()->HasAuthority() || Change.StackCount <= 0 ||
		!Grant.Resolve(Change.Definition, Change.Slot))
	{
		return false;
	}

	const bool bGrant = Change.Action == EArenaLoadoutAction::Grant;
	if (!Grant.RequiresPawn())
	{
		// Only plain inventory objects may be reinserted. Combat sources belong to exactly one grant and one life.
		if (!bGrant || Change.Grenade)
		{
			return false;
		}
		if (!Change.Item)
		{
			return true;
		}
		return IsValid(Change.Item) && Change.Item->GetOuter() == GetOwner() && Change.Item->GetItemDef() == Change.Definition &&
			!InventoryList.Entries.ContainsByPredicate([&Change](const FArenaInventoryEntry& Entry)
			{
				return Entry.Instance == Change.Item;
			});
	}

	const UArenaAbilitySystemComponent* ASC = GetCurrentAbilitySystem();
	if (!ASC || Change.StackCount != 1)
	{
		return false;
	}
	if (bGrant)
	{
		if (Change.Item || Change.Grenade)
		{
			return false;
		}
		if (Grant.Slot.IsValid())
		{
			for (const FArenaInventoryEntry& Entry : InventoryList.Entries)
			{
				const auto* Existing = IsValid(Entry.Instance) ? Entry.Instance->FindFragmentByClass<UInventoryFragment_LoadoutItemData>() : nullptr;
				if (Existing && Existing->LoadoutTypeTag == Grant.Slot)
				{
					return false;
				}
			}

			const FGameplayTag Input = Grant.AbilitySet->GetAbilityGrants()[0].InputTag;
			for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
			{
				if (!Spec.PendingRemove && Spec.GetDynamicSpecSourceTags().HasTagExact(Input))
				{
					return false;
				}
			}
		}
	}
	else
	{
		if (!Change.Slot.IsValid() || !IsValid(Change.Item) || Change.Item->GetItemDef() != Change.Definition ||
			!IsGrantedItem(Change.Item, Grant.Slot))
		{
			return false;
		}
		if (Change.Action == EArenaLoadoutAction::Remove)
		{
			return true;
		}
		if (Change.Action == EArenaLoadoutAction::Reset)
		{
			return Grant.Grenade != nullptr;
		}
		if (Change.Action != EArenaLoadoutAction::Configure)
		{
			return false;
		}
		if (Grant.Grenade)
		{
			return IsValid(Change.Grenade) && Change.Grenade->CanReplace(Grant.Grenade);
		}
	}

	return !Change.Grenade && Change.Mobility.IsValid() && Change.Deployment.IsValid();
}

void UArenaInventoryManagerComponent::RevokeItem(UArenaInventoryItemInstance* Item, APawn* Pawn)
{
	Item->OnRemoved();
	for (UArenaInventoryItemFragment* Fragment : Item->GetItemDef().GetDefaultObject()->Fragments)
	{
		if (IsValid(Fragment))
		{
			Fragment->OnInstanceRemoved(Item, Pawn);
		}
	}
}

int32 UArenaInventoryManagerComponent::RemoveEntry(UArenaInventoryItemInstance* Item)
{
	const int32 Index = InventoryList.Entries.IndexOfByPredicate([Item](const FArenaInventoryEntry& Entry)
	{
		return Entry.Instance == Item;
	});
	if (Index == INDEX_NONE)
	{
		return 0;
	}

	const FArenaInventoryEntry Removed = InventoryList.Entries[Index];
	bLoadoutChanged |= Removed.GrantedAbility.IsValid();
	InventoryList.Entries.RemoveAt(Index);
	InventoryList.MarkArrayDirty();
	if (IsUsingRegisteredSubObjectList() && IsReadyForReplication())
	{
		RemoveReplicatedSubObject(Item);
	}
	RevokeItem(Item, Removed.GrantedPawn);
	return Removed.StackCount;
}

void UArenaInventoryManagerComponent::RemoveItemInstance(UArenaInventoryItemInstance* ItemInstance)
{
	if (bApplyingLoadout || !GetOwner() || !GetOwner()->HasAuthority() || !IsValid(ItemInstance) || ItemInstance->GetOuter() != GetOwner())
	{
		return;
	}
	bApplyingLoadout = true;
	ON_SCOPE_EXIT { FinishLoadoutChange(); };
	RemoveEntryAndNotify(ItemInstance);
}

void UArenaInventoryManagerComponent::RemoveEntryAndNotify(UArenaInventoryItemInstance* ItemInstance)
{
	const int32 RemovedCount = RemoveEntry(ItemInstance);
	if (RemovedCount > 0)
	{
		InventoryList.BroadcastChangeMessage(ItemInstance, RemovedCount, 0);
	}
}

void UArenaInventoryManagerComponent::ClearInventory()
{
	if (!GetOwner() || !GetOwner()->HasAuthority())
	{
		return;
	}

	// A clear can originate in a grant or removal listener. Drain it after that mutation returns.
	bClearPending = true;
	if (!bApplyingLoadout)
	{
		bApplyingLoadout = true;
		FinishLoadoutChange();
	}
}


TArray<UArenaInventoryItemInstance*> UArenaInventoryManagerComponent::GetAllItems() const
{
	return InventoryList.GetAllItems();
}

void UArenaInventoryManagerComponent::InitializeForPawn(APawn* Pawn)
{
	APlayerController* Player = Cast<APlayerController>(GetOwner());
	AArenaPlayerState* State = Pawn ? Pawn->GetPlayerState<AArenaPlayerState>() : nullptr;
	const UArenaAbilitySystemComponent* ASC = IsValid(State) ? State->GetArenaAbilitySystemComponent() : nullptr;
	if (!IsValid(Player) || !Player->HasAuthority() || !IsValid(Pawn) || !IsValid(ASC) ||
		Player->GetPawn() != Pawn || Pawn->GetController() != Player || Player->PlayerState != State ||
		ASC->GetAvatarActor() != Pawn || ASC->GetOwnerActor() != State || UAbilitySystemGlobals::GetAbilitySystemComponentFromActor(Pawn) != ASC)
	{
		return;
	}

	if (bApplyingLoadout)
	{
		if (ActivePawn != Pawn)
		{
			PendingPawn = Pawn;
		}
		return;
	}

	if (ActivePawn != Pawn)
	{
		ActivePawn = Pawn;
		bStartingLoadoutReady = false;
	}
	else if (bStartingLoadoutReady)
	{
		// A previous listener may have deferred its own grants. Never recreate a deliberately removed base item.
		State->OnLoadoutEdited.Broadcast(Pawn);
		return;
	}

	if (StartingLoadout.PrimaryItem && !FindItemInSlot(TAG_LoadoutType_Grenade_PrimaryGrenade) &&
		!TryGrantItem(StartingLoadout.PrimaryItem, TAG_LoadoutType_Grenade_PrimaryGrenade) && ActivePawn == Pawn)
	{
		UE_LOG(LogArenaInventory, Error, TEXT("Failed to grant starting primary item for %s"), *GetNameSafe(Player));
	}
	if (ActivePawn != Pawn)
	{
		return;
	}
	if (StartingLoadout.SecondaryItem && !FindItemInSlot(TAG_LoadoutType_Grenade_SecondaryGrenade) &&
		!TryGrantItem(StartingLoadout.SecondaryItem, TAG_LoadoutType_Grenade_SecondaryGrenade) && ActivePawn == Pawn)
	{
		UE_LOG(LogArenaInventory, Error, TEXT("Failed to grant starting secondary item for %s"), *GetNameSafe(Player));
	}
	if (ActivePawn == Pawn && !bStartingLoadoutReady)
	{
		// Also handle controllers with no configured starting items or a previously deferred grant.
		PublishLoadoutChange();
	}
}

void UArenaInventoryManagerComponent::PublishLoadoutChange()
{
	if (bApplyingLoadout)
	{
		return;
	}

	bLoadoutChanged = false;
	APawn* Pawn = ActivePawn.Get();
	if (!Pawn || !GetCurrentAbilitySystem())
	{
		return;
	}

	AArenaPlayerState* State = Pawn->GetPlayerState<AArenaPlayerState>();
	if (bStartingLoadoutReady)
	{
		State->OnLoadoutEdited.Broadcast(Pawn);
		return;
	}

	const auto IsReady = [this](FGameplayTag Slot, TSubclassOf<UArenaInventoryItemDefinition> Definition)
	{
		if (!Definition)
		{
			return true;
		}
		const UArenaInventoryItemInstance* Item = FindGrantedItem(Slot);
		return Item && Item->GetItemDef() == Definition;
	};
	if (IsReady(TAG_LoadoutType_Grenade_PrimaryGrenade, StartingLoadout.PrimaryItem) &&
		IsReady(TAG_LoadoutType_Grenade_SecondaryGrenade, StartingLoadout.SecondaryItem))
	{
		// Subscribers may synchronously grant more items to this life.
		bStartingLoadoutReady = true;
		State->OnLoadoutChanged.Broadcast(Pawn);
	}
}

bool UArenaInventoryManagerComponent::CheckStagedGrant(FArenaInventoryEntry& Entry, const FArenaItemGrant& Grant) const
{
	if (!IsValid(Entry.Instance) || Entry.ConfigurationRevision != Entry.Instance->GetConfigurationRevision())
	{
		return false;
	}

	if (Grant.Slot.IsValid())
	{
		Entry.GrantedAbility = FindGrantedAbility(Entry.Instance, Grant);
		return Entry.GrantedAbility.IsValid();
	}
	if (!Grant.AbilitySet)
	{
		return true;
	}

	// A non-combat set can grant several abilities. None may be missing or deferred by GAS.
	const UArenaAbilitySystemComponent* ASC = GetCurrentAbilitySystem();
	if (!ASC)
	{
		return false;
	}
	int32 Count = 0;
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.SourceObject.Get() == Entry.Instance && !Spec.PendingRemove && Spec.Ability && Spec.Handle.IsValid())
		{
			++Count;
		}
	}
	return Count == Grant.AbilitySet->GetAbilityGrants().Num();
}

bool UArenaInventoryManagerComponent::ApplyLoadoutChanges(TArrayView<FArenaLoadoutChange> Changes)
{
	if (bApplyingLoadout || Changes.IsEmpty())
	{
		return false;
	}

	bApplyingLoadout = true;
	ON_SCOPE_EXIT { FinishLoadoutChange(); };
	TArray<FArenaItemGrant, TInlineAllocator<4>> Grants;
	TArray<FArenaInventoryEntry, TInlineAllocator<4>> Staged;
	for (const FArenaLoadoutChange& Change : Changes)
	{
		FArenaItemGrant Grant;
		if (!ValidateChange(Change, Grant) || (Changes.Num() > 1 && !Grant.Slot.IsValid()) ||
			Grants.ContainsByPredicate([&Grant](const FArenaItemGrant& Existing)
			{
				return Grant.Slot == Existing.Slot;
			}))
		{
			return false;
		}
		Grants.Add(Grant);
		FArenaInventoryEntry& Entry = Staged.AddDefaulted_GetRef();
		if (Change.Action != EArenaLoadoutAction::Grant)
		{
			Entry.ConfigurationRevision = Change.Item->GetConfigurationRevision();
		}
	}

	// Grants can fail even after validation (for example when GAS defers an ability). Stage them outside the
	// replicated list. No existing item, configuration revision or cosmetic changes until all grants succeed.
	APawn* Pawn = ActivePawn.Get();
	for (int32 Index = 0; Index < Changes.Num(); ++Index)
	{
		const FArenaLoadoutChange& Change = Changes[Index];
		if (Change.Action != EArenaLoadoutAction::Grant)
		{
			continue;
		}

		const FArenaItemGrant& Grant = Grants[Index];
		FArenaInventoryEntry& Entry = Staged[Index];
		Entry.Instance = Change.Item;
		if (!Entry.Instance)
		{
			Entry.Instance = Grant.CreateInstance(GetOwner());
			Entry.Instance->InitializeItem(Change, Grant);
		}
		Entry.GrantedPawn = Pawn;
		Entry.StackCount = Change.StackCount;
		Entry.ConfigurationRevision = Entry.Instance->GetConfigurationRevision();
		for (UArenaInventoryItemFragment* Fragment : Change.Definition.GetDefaultObject()->Fragments)
		{
			Fragment->OnInstanceCreated(Entry.Instance, Pawn);
		}
	}

	// A later grant may have triggered callbacks. Validate all sources together, including the first new grant.
	for (int32 Index = 0; Index < Changes.Num(); ++Index)
	{
		const FArenaItemGrant& Grant = Grants[Index];
		FArenaInventoryEntry& Entry = Staged[Index];
		const FArenaLoadoutChange& Change = Changes[Index];
		const bool bValid = Change.Action == EArenaLoadoutAction::Grant ? CheckStagedGrant(Entry, Grant) :
			IsGrantedItem(Change.Item, Grant.Slot) && Entry.ConfigurationRevision == Change.Item->GetConfigurationRevision();
		if (!bValid || bClearPending)
		{
			for (FArenaInventoryEntry& Pending : Staged)
			{
				if (Pending.Instance)
				{
					RevokeItem(Pending.Instance, Pawn);
				}
			}
			return false;
		}
	}

	// Commit the full configuration before callbacks, including resets of transient item state.
	for (int32 Index = 0; Index < Changes.Num(); ++Index)
	{
		FArenaLoadoutChange& Change = Changes[Index];
		if (Change.Action == EArenaLoadoutAction::Grant)
		{
			FArenaInventoryEntry& Entry = InventoryList.Entries.Add_GetRef(Staged[Index]);
			InventoryList.MarkItemDirty(Entry);
			Change.Item = Entry.Instance;
			bLoadoutChanged |= Entry.GrantedAbility.IsValid();
			if (IsUsingRegisteredSubObjectList() && IsReadyForReplication())
			{
				AddReplicatedSubObject(Change.Item, COND_OwnerOnly);
			}
		}
		else if (Change.Action != EArenaLoadoutAction::Remove)
		{
			Change.Item->ApplyValidatedChange(Change, Grants[Index], GetOwner());
		}
	}

	for (int32 Index = 0; Index < Changes.Num(); ++Index)
	{
		const FArenaLoadoutChange& Change = Changes[Index];
		if (Change.Action == EArenaLoadoutAction::Remove)
		{
			RemoveEntry(Change.Item);
		}
		else if (Change.Action == EArenaLoadoutAction::Reset)
		{
			Change.Item->OnConfigurationReset();
		}
	}

	for (const FArenaLoadoutChange& Change : Changes)
	{
		if (bClearPending)
		{
			return false;
		}
		if (Change.Action == EArenaLoadoutAction::Grant)
		{
			Change.Item->OnGranted(Pawn);
			// Cosmetics are optional and may only observe a fully committed grant.
			if (const auto* Cosmetic = Change.Item->FindFragmentByClass<UInventoryFragment_EquippableItem>())
			{
				Cosmetic->EquipCosmetic(Change.Item, Pawn);
			}
			InventoryList.BroadcastChangeMessage(Change.Item, 0, Change.StackCount);
		}
		else if (Change.Action == EArenaLoadoutAction::Remove)
		{
			InventoryList.BroadcastChangeMessage(Change.Item, Change.StackCount, 0);
		}
	}
	return !bClearPending;
}

void UArenaInventoryManagerComponent::FinishLoadoutChange()
{
	// Unpossessing inside an item callback must not leave old specs attached to the next avatar.
	// Keep the mutation guard during teardown, then grant only to a still-possessed replacement.
	if (bClearPending)
	{
		for (UArenaInventoryItemInstance* Item : InventoryList.GetAllItems())
		{
			RemoveEntryAndNotify(Item);
		}
		bClearPending = false;
	}
	bApplyingLoadout = false;
	if (APawn* Pawn = PendingPawn.Get())
	{
		PendingPawn.Reset();
		InitializeForPawn(Pawn);
	}
	else if (bLoadoutChanged)
	{
		PublishLoadoutChange();
	}
}

void UArenaInventoryManagerComponent::ReleasePawn(APawn* Pawn)
{
	if (!GetOwner()->HasAuthority() || !Pawn || ActivePawn != Pawn)
	{
		return;
	}

	ActivePawn.Reset();
	bStartingLoadoutReady = false;
	{
		TGuardValue<bool> Guard(bApplyingLoadout, true);
		if (AArenaPlayerState* State = Pawn->GetPlayerState<AArenaPlayerState>())
		{
			State->OnLoadoutChanged.Broadcast(nullptr);
		}
		if (auto* Gear = Pawn->FindComponentByClass<UArenaEquipmentManagerComponent>())
		{
			Gear->UnequipAll();
		}
	}
	ClearInventory();
}

void UArenaInventoryManagerComponent::NotifyItemConfigurationChanged(UArenaInventoryItemInstance* Item)
{
	for (FArenaInventoryEntry& Entry : InventoryList.Entries)
	{
		if (Entry.Instance == Item)
		{
			Entry.ConfigurationRevision = Item->GetConfigurationRevision();
			InventoryList.MarkItemDirty(Entry);
			bLoadoutChanged = true;
			PublishLoadoutChange();
			return;
		}
	}
}

UArenaInventoryItemInstance* UArenaInventoryManagerComponent::FindItemInSlot(FGameplayTag Slot) const
{
	const auto* Player = Cast<APlayerController>(GetOwner());
	const APawn* Pawn = Player ? Player->GetPawn() : nullptr;
	if (!Slot.IsValid() || !IsValid(Pawn))
	{
		return nullptr;
	}

	UArenaInventoryItemInstance* Found = nullptr;
	for (const FArenaInventoryEntry& Entry : InventoryList.Entries)
	{
		UArenaInventoryItemInstance* Item = Entry.Instance;
		if (Entry.GrantedPawn != Pawn || !IsValid(Item) || Item->GetOuter() != Player)
		{
			continue;
		}
		const auto* Loadout = Item->FindFragmentByClass<UInventoryFragment_LoadoutItemData>();
		if (Loadout && Loadout->LoadoutTypeTag == Slot)
		{
			if (Found || Entry.StackCount != 1)
			{
				return nullptr;
			}
			Found = Item;
		}
	}
	return Found;
}

UArenaInventoryItemInstance* UArenaInventoryManagerComponent::FindItemForCooldownSlot(FGameplayTag SlotTag) const
{
	if (SlotTag == TAG_GrenadeSlot_1)
	{
		return FindItemInSlot(TAG_LoadoutType_Grenade_PrimaryGrenade);
	}
	if (SlotTag == TAG_GrenadeSlot_2)
	{
		return FindItemInSlot(TAG_LoadoutType_Grenade_SecondaryGrenade);
	}
	return FindItemInSlot(SlotTag);
}

UArenaInventoryItemInstance* UArenaInventoryManagerComponent::FindGrantedItem(FGameplayTag Slot) const
{
	UArenaInventoryItemInstance* Item = FindItemInSlot(Slot);
	return Item && IsGrantedItem(Item, Slot) ? Item : nullptr;
}

FGameplayAbilitySpecHandle UArenaInventoryManagerComponent::GetRecordedGrant(const UArenaInventoryItemInstance* Item) const
{
	const FArenaInventoryEntry* Entry = InventoryList.Entries.FindByPredicate([Item](const FArenaInventoryEntry& Candidate)
	{
		return Item && Candidate.Instance == Item;
	});
	return Entry ? Entry->GrantedAbility : FGameplayAbilitySpecHandle();
}

bool UArenaInventoryManagerComponent::IsGrantedItem(const UArenaInventoryItemInstance* Item, FGameplayTag Slot) const
{
	if (!IsValid(Item) || FindItemInSlot(Slot) != Item || !Item->GetConfigurationRevision())
	{
		return false;
	}

	FArenaItemGrant Grant;
	if (!Grant.Resolve(Item->GetItemDef(), Slot))
	{
		return false;
	}

	// Entry, item and ASC spec may all arrive in different network updates.
	FGameplayAbilitySpecHandle Expected;
	for (const FArenaInventoryEntry& Entry : InventoryList.Entries)
	{
		if (Entry.Instance == Item)
		{
			if (Expected.IsValid() || !Entry.GrantedAbility.IsValid() || Entry.StackCount != 1 ||
				Entry.ConfigurationRevision != Item->GetConfigurationRevision())
			{
				return false;
			}
			Expected = Entry.GrantedAbility;
		}
		else if (IsValid(Entry.Instance) && Entry.Instance->GetItemDef() == Item->GetItemDef())
		{
			return false;
		}
	}
	return Expected.IsValid() && FindGrantedAbility(Item, Grant) == Expected;
}

FGameplayAbilitySpecHandle UArenaInventoryManagerComponent::FindGrantedAbility(
	const UArenaInventoryItemInstance* Item, const FArenaItemGrant& Grant) const
{
	const UArenaAbilitySystemComponent* ASC = GetCurrentAbilitySystem();
	if (!ASC || !Grant.AbilitySet || !Grant.Slot.IsValid())
	{
		return {};
	}

	if (GetOwner()->HasAuthority() && Item->GrantAbilitySystem.Get() != ASC)
	{
		return {};
	}

	if (Grant.Grenade)
	{
		const UArenaGrenadeDefinitionData* Current = Item->GetCurrentGrenadeDef();
		if (!IsValid(Current) || !Current->CanReplace(Grant.Grenade))
		{
			return {};
		}
	}
	else if (Grant.Slot == TAG_LoadoutType_Ability_MovementAbility)
	{
		const auto* Settings = Item->GetSkillSettings<FArenaMobilitySettings>();
		if (!Settings || !Settings->IsValid())
		{
			return {};
		}
	}
	else
	{
		const auto* Settings = Item->GetSkillSettings<FArenaDeploymentSettings>();
		if (!Settings || !Settings->IsValid())
		{
			return {};
		}
	}

	const FArenaAbilitySet_GameplayAbility& Ability = Grant.AbilitySet->GetAbilityGrants()[0];
	FGameplayAbilitySpecHandle Result;
	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		if (Spec.PendingRemove)
		{
			continue;
		}
		const bool bSameSource = Spec.SourceObject.Get() == Item;
		const bool bSameInput = Spec.GetDynamicSpecSourceTags().HasTagExact(Ability.InputTag);
		if (bSameSource || bSameInput)
		{
			if (Result.IsValid() || !bSameSource || !bSameInput || !Spec.Handle.IsValid() || Spec.RemoveAfterActivation ||
				!Spec.Ability || Spec.Ability->GetClass() != Ability.Ability.Get() || Spec.Level != Ability.AbilityLevel)
			{
				return {};
			}
			for (FGameplayTag Tag : Spec.GetDynamicSpecSourceTags())
			{
				if (Tag != Ability.InputTag && UInventoryFragment_LoadoutItemData::IsCombatInput(Tag))
				{
					return {};
				}
			}
			Result = Spec.Handle;
		}
	}
	return Result;
}

void UArenaInventoryManagerComponent::NotifyCombatActionChanged() const
{
	// Commands, inventory entries, item revisions and ASC specs can arrive in different updates.
	if (const auto* ASC = GetCurrentAbilitySystem())
	{
		ASC->OnCombatActionChanged.Broadcast();
	}
}

void UArenaInventoryManagerComponent::NotifyItemDefinitionReady(UArenaInventoryItemInstance* Item) const
{
	// An item subobject can receive its definition after its inventory entry has already arrived.
	for (const FArenaInventoryEntry& Entry : InventoryList.Entries)
	{
		if (Entry.Instance == Item)
		{
			InventoryList.BroadcastChangeMessage(Item, Entry.StackCount, Entry.StackCount);
			NotifyCombatActionChanged();
			return;
		}
	}
}

const FArenaInventoryEntry& UArenaInventoryManagerComponent::FindFirstItemStackByDefinition(
	const TSubclassOf<UArenaInventoryItemDefinition>& ItemDef) const
{
	for (const FArenaInventoryEntry& Entry : InventoryList.Entries)
	{
		UArenaInventoryItemInstance* Instance = Entry.Instance;

		if (IsValid(Instance) && Instance->GetItemDef() == ItemDef)
		{
			return Entry;
		}
	}

	// Return a default empty entry if nothing is found
	static const FArenaInventoryEntry EmptyEntry;
	return EmptyEntry;
}

int32 UArenaInventoryManagerComponent::GetTotalItemCountByDefinition(
	const TSubclassOf<UArenaInventoryItemDefinition>& ItemDef) const
{
	int32 TotalCount = 0;

	for (const FArenaInventoryEntry& Entry : InventoryList.Entries)
	{
		UArenaInventoryItemInstance* Instance = Entry.Instance;

		if (IsValid(Instance) && Instance->GetItemDef() == ItemDef)
		{
			TotalCount += FMath::Min(Entry.StackCount, MAX_int32 - TotalCount);
		}
	}

	return TotalCount;
}

bool UArenaInventoryManagerComponent::ConsumeItemsByDefinition(const TSubclassOf<UArenaInventoryItemDefinition>& ItemDef,
	const int32 NumToConsume)
{
	if (bApplyingLoadout || !GetOwner() || !GetOwner()->HasAuthority() || NumToConsume <= 0 || !IsValid(ItemDef.Get()) ||
		ItemDef.GetDefaultObject()->FindFragmentByClass(UInventoryFragment_LoadoutItemData::StaticClass()))
	{
		return false;
	}

	bApplyingLoadout = true;
	ON_SCOPE_EXIT { FinishLoadoutChange(); };
	if (GetTotalItemCountByDefinition(ItemDef) < NumToConsume)
	{
		return false;
	}

	struct FConsumedStack
	{
		UArenaInventoryItemInstance* Item;
		int32 OldCount;
		int32 NewCount;
	};
	TArray<FConsumedStack, TInlineAllocator<4>> Consumed;
	int32 Remaining = NumToConsume;
	for (FArenaInventoryEntry& Entry : InventoryList.Entries)
	{
		if (!IsValid(Entry.Instance) || Entry.Instance->GetItemDef() != ItemDef)
		{
			continue;
		}

		const int32 Amount = FMath::Min(Entry.StackCount, Remaining);
		Consumed.Add({Entry.Instance, Entry.StackCount, Entry.StackCount - Amount});
		if (Amount < Entry.StackCount)
		{
			Entry.StackCount -= Amount;
			InventoryList.MarkItemDirty(Entry);
		}
		Remaining -= Amount;
		if (Remaining == 0)
		{
			break;
		}
	}

	// Listeners must see the final count, even when the request spans several stacks.
	for (const FConsumedStack& Stack : Consumed)
	{
		if (Stack.NewCount == 0)
		{
			RemoveEntry(Stack.Item);
		}
	}
	for (const FConsumedStack& Stack : Consumed)
	{
		InventoryList.BroadcastChangeMessage(Stack.Item, Stack.OldCount, Stack.NewCount);
	}
	return true;
}

void UArenaInventoryManagerComponent::ReadyForReplication()
{
	Super::ReadyForReplication();

	// Register existing UArenaInventoryItemInstance
	if (IsUsingRegisteredSubObjectList())
	{
		for (const FArenaInventoryEntry& Entry : InventoryList.Entries)
		{
			UArenaInventoryItemInstance* Instance = Entry.Instance;

			if (IsValid(Instance))
			{
				AddReplicatedSubObject(Instance, COND_OwnerOnly);
			}
		}
	}
}


bool UArenaInventoryManagerComponent::ReplicateSubobjects(UActorChannel* Channel, FOutBunch* Bunch,
	FReplicationFlags* RepFlags)
{
	bool WroteSomething = Super::ReplicateSubobjects(Channel, Bunch, RepFlags);
	if (!RepFlags || !RepFlags->bNetOwner)
	{
		return WroteSomething;
	}
	
	for (FArenaInventoryEntry& Entry : InventoryList.Entries)
	{
		UArenaInventoryItemInstance* Instance = Entry.Instance;

		if (Instance && IsValid(Instance))
		{
			WroteSomething |= Channel->ReplicateSubobject(Instance, *Bunch, *RepFlags);
		}
	}
	
	return WroteSomething;
}
