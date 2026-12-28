// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameplayAbilitySpecHandle.h"
#include "Player/ArenaProgressionDefinition.h"
#include "ArenaProgressionComponent.generated.h"

class AArenaCharacter;
class AArenaPlayerController;
class UArenaInventoryItemInstance;
class UArenaInventoryManagerComponent;
struct FArenaEliminationMessage;

/** Owner-only evidence for a tracked slot. An invalid grant means the server rejected this binding. */
USTRUCT()
struct ARENA_API FArenaTalentSlotBinding
{
	GENERATED_BODY()

	UPROPERTY()
	EArenaTalentSlot Slot = EArenaTalentSlot::Primary;

	UPROPERTY()
	FGameplayAbilitySpecHandle Grant;

	UPROPERTY()
	uint32 ConfigurationRevision = 0;

	bool operator==(const FArenaTalentSlotBinding& Other) const = default;
};

USTRUCT()
struct ARENA_API FArenaProgressionSnapshot
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<AArenaCharacter> Avatar;

	UPROPERTY()
	TArray<FName> Owned;

	UPROPERTY()
	TArray<FArenaTalentSlotBinding> SlotBindings;

	UPROPERTY()
	int32 Balance = 0;

	UPROPERTY()
	uint32 Revision = 0;

	const FArenaTalentSlotBinding* FindBinding(EArenaTalentSlot Slot) const;
	bool IsSlotUnavailable(EArenaTalentSlot Slot) const;
};

DECLARE_MULTICAST_DELEGATE(FArenaProgressionChanged);
DECLARE_MULTICAST_DELEGATE_TwoParams(FArenaPurchaseCompleted, FName, EArenaPurchaseResult);

/** Lives on PlayerState across deaths. No client-supplied price, item, effect, team or death report. */
UCLASS()
class ARENA_API UArenaProgressionComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UArenaProgressionComponent();

	static UArenaProgressionComponent* Find(const APawn* Pawn);

	/** Shared defaults on PlayerState. The personal snapshot replicates only to the owning player. */
	UPROPERTY(EditDefaultsOnly, Category = "Progression")
	TObjectPtr<UArenaProgressionDefinition> ProgressionDefinition;

	const UArenaProgressionDefinition* GetDefinition() const { return ProgressionDefinition; }

	const FArenaProgressionSnapshot& GetSnapshot() const { return State; }
	FArenaTalentBuild Resolve(EArenaTalentSlot Slot) const;
	FArenaTalentBuild Resolve(EArenaTalentSlot Slot, const TArray<FName>& Owned) const;

	bool MatchesCurrentBuild(EArenaTalentSlot Slot) const;
	bool HasBlockedTrainingRefund() const;
	bool HasTrainingAccess() const;
	bool CanShop() const;
	bool CanOpenTalentTree() const;
	void RequestPurchase(FName Id);
	// Server-only interactions. These functions are deliberately not RPCs.
	bool AddTrainingCharge(int32 Amount);
	bool RefundTrainingBuild();

	FArenaProgressionChanged OnChanged;
	FArenaPurchaseCompleted OnPurchaseCompleted;

	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void OnRegister() override;
	virtual void OnUnregister() override;

private:
	UPROPERTY(ReplicatedUsing = OnRep_State)
	FArenaProgressionSnapshot State;

	TWeakObjectPtr<UWorld> MatchWorld;

	/** Identity comes from the base loadout or our own grant, never a later same-definition replacement. */
	struct FLifeItem
	{
		TWeakObjectPtr<UArenaInventoryItemInstance> Instance;
		uint32 AppliedRevision = 0;
	};

	TMap<EArenaTalentSlot, FLifeItem> LifeItems;
	TWeakObjectPtr<const UArenaProgressionDefinition> ValidatedDefinition;

	struct FPendingRequest
	{
		FName Id;
		uint32 Revision;
		TWeakObjectPtr<AArenaCharacter> Avatar;
	};

	TArray<FPendingRequest> PendingRequests;
	TArray<TPair<FName, uint32>> PendingReceipts;
	bool bApplyingPurchase = false;

	AArenaPlayerController* Controller() const;
	UArenaInventoryManagerComponent* GetInventory() const;
	void HandleLoadoutChanged(APawn* Pawn);
	void HandleLoadoutEdited(APawn* Pawn);
	bool RefreshSlotBindings(const UArenaInventoryManagerComponent* Inventory);
	void HandleElimination(FGameplayTag Channel, const FArenaEliminationMessage& Message);
	bool ReapplyTalents(UArenaInventoryManagerComponent* Inventory);
	bool CollectPurchasedSlots(TArray<EArenaTalentSlot>& Slots, int64& Cost) const;
	UArenaInventoryItemInstance* FindLifeItem(const UArenaInventoryManagerComponent* Inventory, EArenaTalentSlot Slot) const;
	void NotifyChanged();

	FGameplayMessageListenerHandle EliminationListener;
	void Award(int32 Amount);
	EArenaPurchaseResult Purchase(FName Id, uint32 Revision, AArenaCharacter* Avatar);

	UFUNCTION()
	void OnRep_State();

	UFUNCTION(Server, Reliable)
	void ServerPurchase(FName Id, uint32 Revision, AArenaCharacter* Avatar);

	UFUNCTION(Client, Reliable)
	void ClientPurchaseResult(FName Id, EArenaPurchaseResult Result, uint32 Revision);
};
