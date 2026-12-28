// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "Net/Serialization/FastArraySerializer.h"
#include "GameplayTagContainer.h"
#include "GameplayAbilitySpecHandle.h"

#include "ArenaInventoryManagerComponent.generated.h"

struct FFrame;
struct FArenaInventoryList;
struct FArenaItemGrant;
struct FArenaLoadoutChange;
class UArenaAbilitySystemComponent;
struct FNetDeltaSerializeInfo;
struct FReplicationFlags;
class UArenaInventoryItemDefinition;
class UArenaInventoryManagerComponent;
class UArenaInventoryItemInstance;

/** Base equipment is independent of any optional source of upgrades. */
USTRUCT(BlueprintType)
struct ARENA_API FArenaStartingLoadout
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, Category = "Equipment")
	TSubclassOf<UArenaInventoryItemDefinition> PrimaryItem;

	UPROPERTY(EditDefaultsOnly, Category = "Equipment")
	TSubclassOf<UArenaInventoryItemDefinition> SecondaryItem;
};

/** Stack notification. Consumers can query the updated inventory even on removal. */
USTRUCT(BlueprintType)
struct FArenaInventoryChangeMessage
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category=Inventory)
	TObjectPtr<UActorComponent> InventoryOwner = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = Inventory)
	TObjectPtr<UArenaInventoryItemInstance> Instance = nullptr;

	UPROPERTY(BlueprintReadOnly, Category=Inventory)
	int32 NewCount = 0;

	UPROPERTY(BlueprintReadOnly, Category=Inventory)
	int32 Delta = 0;
};

/** A single entry in an inventory */
USTRUCT(BlueprintType)
struct FArenaInventoryEntry : public FFastArraySerializerItem
{
	GENERATED_USTRUCT_BODY()

	FArenaInventoryEntry()
	{}

	FString GetDebugString() const;

private:
	friend FArenaInventoryList;
	friend UArenaInventoryManagerComponent;

	UPROPERTY()
	TObjectPtr<UArenaInventoryItemInstance> Instance = nullptr;

	UPROPERTY()
	int32 StackCount = 0;

	/** Prevent a late spec from an earlier life from matching the new avatar. */
	UPROPERTY()
	TObjectPtr<APawn> GrantedPawn = nullptr;

	UPROPERTY()
	uint32 ConfigurationRevision = 0;

	/** A spec with a reused input and source must not impersonate the original grant. */
	UPROPERTY()
	FGameplayAbilitySpecHandle GrantedAbility;

	UPROPERTY(NotReplicated)
	int32 LastObserverCount = INDEX_NONE;
};

/** List of inventory items */
USTRUCT(BlueprintType)
struct FArenaInventoryList : public FFastArraySerializer
{
	GENERATED_BODY()

	FArenaInventoryList()
		: OwnerComponent(nullptr)
	{
	}

	FArenaInventoryList(UActorComponent* InOwnerComponent)
		: OwnerComponent(InOwnerComponent)
	{
	}

	TArray<UArenaInventoryItemInstance*> GetAllItems() const;

public:

	// ~FFastArraySerializer contract
	void PreReplicatedRemove(const TArrayView<int32> RemovedIndices, int32 FinalSize);
	void PostReplicatedAdd(const TArrayView<int32> AddedIndices, int32 FinalSize);
	void PostReplicatedChange(const TArrayView<int32> ChangedIndices, int32 FinalSize);
	void PostReplicatedReceive(const FFastArraySerializer::FPostReplicatedReceiveParameters& Parameters);
	// ~End of FFastArraySerializer contract

	bool NetDeltaSerialize(FNetDeltaSerializeInfo& DeltaParms)
	{
		return FFastArraySerializer::FastArrayDeltaSerialize<FArenaInventoryEntry, FArenaInventoryList>(Entries, DeltaParms, *this);
	}

private:
	void BroadcastChangeMessage(UArenaInventoryItemInstance* Item, int32 OldCount, int32 NewCount) const;

	// Removed entries are still present during PreReplicatedRemove.
	TArray<FArenaInventoryEntry> PendingRemovals;

	friend UArenaInventoryManagerComponent;

	UPROPERTY()
	TArray<FArenaInventoryEntry> Entries;
	
	UPROPERTY(NotReplicated)
	TObjectPtr<UActorComponent> OwnerComponent = nullptr;
};


template<>
struct TStructOpsTypeTraits< FArenaInventoryList > : public TStructOpsTypeTraitsBase2< FArenaInventoryList >
{
	enum
	{
		WithNetDeltaSerializer = true,
    };
};



UCLASS(BlueprintType)
class ARENA_API UArenaInventoryManagerComponent : public UActorComponent
{
	GENERATED_BODY()

public:	
	UArenaInventoryManagerComponent(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UPROPERTY(EditDefaultsOnly, Category = "Inventory")
	FArenaStartingLoadout StartingLoadout;

	void InitializeForPawn(APawn* Pawn);
	void ReleasePawn(APawn* Pawn);

	/** Add an item to the current life, granting its abilities if needed. Never replace an occupied slot. */
	UArenaInventoryItemInstance* TryGrantItem(TSubclassOf<UArenaInventoryItemDefinition> Definition, FGameplayTag ExpectedSlot = FGameplayTag());
	bool ApplyLoadoutChanges(TArrayView<FArenaLoadoutChange> Changes);

	/** Inventory presence for the current pawn, even while GAS replication is pending. */
	UFUNCTION(BlueprintPure, Category = "Inventory")
	UArenaInventoryItemInstance* FindItemInSlot(FGameplayTag Slot) const;

	/** The HUD uses grenade cooldown tags and the movement/deployment loadout tags. */
	UFUNCTION(BlueprintPure, Category = "Inventory")
	UArenaInventoryItemInstance* FindItemForCooldownSlot(FGameplayTag SlotTag) const;

	UArenaInventoryItemInstance* FindGrantedItem(FGameplayTag Slot) const;
	bool IsGrantedItem(const UArenaInventoryItemInstance* Item, FGameplayTag Slot) const;

	/** Identity recorded by the inventory. Use IsGrantedItem to validate the live spec. */
	FGameplayAbilitySpecHandle GetRecordedGrant(const UArenaInventoryItemInstance* Item) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category=Inventory)
	bool CanAddItemDefinition(const TSubclassOf<UArenaInventoryItemDefinition>& ItemDef, const int32 StackCount = 1) const;

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category=Inventory)
	UArenaInventoryItemInstance* AddItemDefinition(const TSubclassOf<UArenaInventoryItemDefinition>& ItemDef, const int32 StackCount = 1);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category=Inventory)
	void AddItemInstance(UArenaInventoryItemInstance* ItemInstance, const int32 StackCount);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category=Inventory)
	void RemoveItemInstance(UArenaInventoryItemInstance* ItemInstance);

	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category=Inventory)
	void ClearInventory();

	UFUNCTION(BlueprintCallable, Category=Inventory, BlueprintPure=false)
	TArray<UArenaInventoryItemInstance*> GetAllItems() const;

	UFUNCTION(BlueprintCallable, Category=Inventory, BlueprintPure)
	const FArenaInventoryEntry& FindFirstItemStackByDefinition(const TSubclassOf<UArenaInventoryItemDefinition>& ItemDef) const;

	UFUNCTION(BlueprintCallable, Category=Inventory, BlueprintPure)
	int32 GetTotalItemCountByDefinition(const TSubclassOf<UArenaInventoryItemDefinition>& ItemDef) const;

	/** Consume the full quantity or leave every stack untouched. Combat slots require explicit removal. */
	UFUNCTION(BlueprintCallable, BlueprintAuthorityOnly, Category = "Inventory")
	bool ConsumeItemsByDefinition(const TSubclassOf<UArenaInventoryItemDefinition>& ItemDef, int32 NumToConsume);

	// ~UObject interface
	virtual void ReadyForReplication() override;
	virtual bool ReplicateSubobjects(UActorChannel* Channel, FOutBunch* Bunch, FReplicationFlags* RepFlags) override;
	// ~End of UObject interface

private:
	friend class UArenaInventoryItemInstance;
	friend struct FArenaInventoryList;

	void NotifyCombatActionChanged() const;
	void NotifyItemConfigurationChanged(UArenaInventoryItemInstance* Item);
	void NotifyItemDefinitionReady(UArenaInventoryItemInstance* Item) const;
	const UArenaAbilitySystemComponent* GetCurrentAbilitySystem() const;
	bool ValidateChange(const FArenaLoadoutChange& Change, FArenaItemGrant& Grant) const;
	FGameplayAbilitySpecHandle FindGrantedAbility(const UArenaInventoryItemInstance* Item, const FArenaItemGrant& Grant) const;
	bool CheckStagedGrant(FArenaInventoryEntry& Entry, const FArenaItemGrant& Grant) const;
	void RevokeItem(UArenaInventoryItemInstance* Item, APawn* Pawn);
	int32 RemoveEntry(UArenaInventoryItemInstance* Item);

	void RemoveEntryAndNotify(UArenaInventoryItemInstance* Item);
	void FinishLoadoutChange();
	void PublishLoadoutChange();

	TWeakObjectPtr<APawn> ActivePawn;
	TWeakObjectPtr<APawn> PendingPawn;
	bool bStartingLoadoutReady = false;
	bool bLoadoutChanged = false;
	bool bApplyingLoadout = false;
	bool bClearPending = false;

	UPROPERTY(Replicated)
	FArenaInventoryList InventoryList;
};
