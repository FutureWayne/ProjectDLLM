// Copyright Ludens Studio. All Rights Reserved.

#include "Player/ArenaProgressionComponent.h"

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "Actor/ArenaGroundAreaDefinition.h"
#include "ArenaGameplayTags.h"
#include "ArenaLogChannels.h"
#include "Character/ArenaCharacter.h"
#include "Engine/World.h"
#include "GameState/ArenaGameState.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/ArenaInventoryManagerComponent.h"
#include "Inventory/ArenaItemGrant.h"
#include "Messages/ArenaEliminationMessage.h"
#include "Net/UnrealNetwork.h"
#include "Player/ArenaPlayerController.h"
#include "Player/ArenaPlayerState.h"
#include "Templates/UnrealTemplate.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

namespace
{
	bool IsScoringPhase(const UWorld* World)
	{
		const UArenaGamePhaseSubsystem* Phases = UWorld::GetSubsystem<UArenaGamePhaseSubsystem>(World);
		return Phases && Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing")));
	}

	bool IsGrenadeSlot(EArenaTalentSlot Slot)
	{
		return Slot == EArenaTalentSlot::Primary || Slot == EArenaTalentSlot::Secondary;
	}

	FArenaMobilitySettings MobilitySettings(const FArenaTalentBuild& Build)
	{
		FArenaMobilitySettings Settings;
		Settings.bRefreshPrimary = Build.Has(EArenaTalentModifier::RefreshPrimary);
		Settings.KickSpeedCmPerSec = Build.Value(EArenaTalentModifier::KickSpeedCmPerSec);
		Settings.WallJumpSpeedCmPerSec = Build.Value(EArenaTalentModifier::WallJumpSpeedCmPerSec);
		Settings.ReturnWindowSeconds = Build.Value(EArenaTalentModifier::ReturnWindowSeconds);
		return Settings;
	}

	FArenaDeploymentSettings DeploymentSettings(const FArenaTalentBuild& Build)
	{
		FArenaDeploymentSettings Settings;
		Settings.GroundArea = Build.GroundArea;
		Settings.AmbushRadiusCm = Build.Value(EArenaTalentModifier::AmbushRadiusCm);
		Settings.RepelSpeedCmPerSec = Build.Value(EArenaTalentModifier::RepelSpeedCmPerSec);
		Settings.ReturnAfterDrops = FMath::RoundToInt(Build.Value(EArenaTalentModifier::ReturnAfterDrops));
		Settings.bAimAtTarget = Build.Has(EArenaTalentModifier::AimAtTarget);
		Settings.bFollowCaster = Build.Has(EArenaTalentModifier::FollowCaster);
		return Settings;
	}

	UArenaInventoryItemInstance* FindAppliedItem(const UArenaInventoryManagerComponent* Inventory,
		EArenaTalentSlot Slot, const FArenaTalentBuild& Build)
	{
		UArenaInventoryItemInstance* Item = Inventory->FindGrantedItem(UArenaProgressionDefinition::GetSlotTag(Slot));
		if (!Item || !Build.Item || Item->GetItemDef() != Build.Item)
		{
			return nullptr;
		}
		if (IsGrenadeSlot(Slot))
		{
			return Build.Grenade && Item->GetCurrentGrenadeDef() == Build.Grenade ? Item : nullptr;
		}
		if (Slot == EArenaTalentSlot::Mobility)
		{
			const auto* Settings = Item->GetSkillSettings<FArenaMobilitySettings>();
			return Settings && *Settings == MobilitySettings(Build) ? Item : nullptr;
		}
		const auto* Settings = Item->GetSkillSettings<FArenaDeploymentSettings>();
		return Settings && *Settings == DeploymentSettings(Build) ? Item : nullptr;
	}

	FArenaLoadoutChange MakeLoadoutChange(EArenaTalentSlot Slot, const FArenaTalentBuild& Build, UArenaInventoryItemInstance* Item)
	{
		FArenaLoadoutChange Change;
		Change.Action = Item ? EArenaLoadoutAction::Configure : EArenaLoadoutAction::Grant;
		Change.Slot = UArenaProgressionDefinition::GetSlotTag(Slot);
		Change.Definition = Build.Item;
		Change.Item = Item;
		Change.Grenade = Build.Grenade;
		if (Slot == EArenaTalentSlot::Mobility)
		{
			Change.Mobility = MobilitySettings(Build);
		}
		else if (Slot == EArenaTalentSlot::Deployment)
		{
			Change.Deployment = DeploymentSettings(Build);
		}
		return Change;
	}
}

const FArenaTalentSlotBinding* FArenaProgressionSnapshot::FindBinding(EArenaTalentSlot Slot) const
{
	return SlotBindings.FindByPredicate([Slot](const FArenaTalentSlotBinding& Binding)
	{
		return Binding.Slot == Slot;
	});
}

bool FArenaProgressionSnapshot::IsSlotUnavailable(EArenaTalentSlot Slot) const
{
	const FArenaTalentSlotBinding* Binding = FindBinding(Slot);
	return Binding && !Binding->Grant.IsValid();
}

UArenaProgressionComponent::UArenaProgressionComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	SetIsReplicatedByDefault(true);
}

void UArenaProgressionComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ThisClass, State, COND_OwnerOnly);
}

UArenaProgressionComponent* UArenaProgressionComponent::Find(const APawn* Pawn)
{
	const AArenaPlayerState* Player = Pawn ? Pawn->GetPlayerState<AArenaPlayerState>() : nullptr;
	return Player ? Player->GetProgression() : nullptr;
}

AArenaPlayerController* UArenaProgressionComponent::Controller() const
{
	const AArenaPlayerState* Player = Cast<AArenaPlayerState>(GetOwner());
	return Player ? Player->GetArenaPlayerController() : nullptr;
}

UArenaInventoryManagerComponent* UArenaProgressionComponent::GetInventory() const
{
	const AArenaPlayerController* Player = Controller();
	return Player ? Player->FindComponentByClass<UArenaInventoryManagerComponent>() : nullptr;
}

FArenaTalentBuild UArenaProgressionComponent::Resolve(EArenaTalentSlot Slot) const
{
	return Resolve(Slot, State.Owned);
}

FArenaTalentBuild UArenaProgressionComponent::Resolve(EArenaTalentSlot Slot, const TArray<FName>& Owned) const
{
	const UArenaInventoryManagerComponent* Inventory = GetInventory();
	return ProgressionDefinition && Inventory ? ProgressionDefinition->Resolve(Slot, Owned, Inventory->StartingLoadout) : FArenaTalentBuild();
}

void UArenaProgressionComponent::OnRegister()
{
	Super::OnRegister();
	AArenaPlayerState* Player = Cast<AArenaPlayerState>(GetOwner());
	if (Player && Player->HasAuthority())
	{
		Player->OnLoadoutChanged.AddUObject(this, &ThisClass::HandleLoadoutChanged);
		Player->OnLoadoutEdited.AddUObject(this, &ThisClass::HandleLoadoutEdited);
	}
}

void UArenaProgressionComponent::OnUnregister()
{
	if (AArenaPlayerState* Player = Cast<AArenaPlayerState>(GetOwner()))
	{
		Player->OnLoadoutChanged.RemoveAll(this);
		Player->OnLoadoutEdited.RemoveAll(this);
	}
	EliminationListener.Unregister();
	PendingRequests.Reset();
	PendingReceipts.Reset();
	Super::OnUnregister();
}

void UArenaProgressionComponent::HandleLoadoutChanged(APawn* Pawn)
{
	if (MatchWorld.Get() != GetWorld())
	{
		MatchWorld = GetWorld();
		State = FArenaProgressionSnapshot();
		ValidatedDefinition.Reset();
	}
	if (Pawn && State.Avatar == Pawn)
	{
		return;
	}
	LifeItems.Reset();
	State.SlotBindings.Reset();
	if (!Pawn)
	{
		if (State.Avatar)
		{
			State.Avatar = nullptr;
			++State.Revision;
			NotifyChanged();
		}
		return;
	}

	AArenaCharacter* Character = Cast<AArenaCharacter>(Pawn);
	UArenaInventoryManagerComponent* Inventory = GetInventory();
	if (!Character || Character->GetPlayerState() != GetOwner() || !Inventory || !IsValid(ProgressionDefinition))
	{
		return;
	}
	// Rules are immutable for the match. Each life still validates the actual items and their grants.
	if (ValidatedDefinition.Get() != ProgressionDefinition.Get())
	{
		if (!ProgressionDefinition->IsConfigured())
		{
			return;
		}
		ValidatedDefinition = ProgressionDefinition.Get();
	}
	if (!ReapplyTalents(Inventory))
	{
		UE_LOG(LogArenaInventory, Error, TEXT("Could not reapply upgrades for %s. Base equipment retained."), *GetNameSafe(Character));
		return;
	}

	if (!EliminationListener.IsValid() && UGameplayMessageSubsystem::HasInstance(this))
	{
		EliminationListener = UGameplayMessageSubsystem::Get(this).RegisterListener<FArenaEliminationMessage>(
			TAG_Arena_Elimination_Settled, this, &ThisClass::HandleElimination);
	}
	State.Avatar = Character;
	RefreshSlotBindings(Inventory);
	++State.Revision;
	NotifyChanged();
}

void UArenaProgressionComponent::HandleLoadoutEdited(APawn* Pawn)
{
	// Our own batch publishes before its purchase record has been committed.
	if (bApplyingPurchase || !Pawn || Pawn->GetPlayerState() != GetOwner())
	{
		return;
	}
	if (!State.Avatar)
	{
		// Initial equipment was ready but restoring a paid grant may have been temporarily blocked.
		HandleLoadoutChanged(Pawn);
		return;
	}

	const UArenaInventoryManagerComponent* Inventory = GetInventory();
	if (State.Avatar == Pawn && Inventory && RefreshSlotBindings(Inventory))
	{
		// An external edit changes eligibility, not the purchase ledger or its request revision.
		NotifyChanged();
	}
}

bool UArenaProgressionComponent::RefreshSlotBindings(const UArenaInventoryManagerComponent* Inventory)
{
	TArray<FArenaTalentSlotBinding> Bindings;
	Bindings.Reserve(LifeItems.Num());
	for (const auto& Pair : LifeItems)
	{
		FArenaTalentSlotBinding& Binding = Bindings.AddDefaulted_GetRef();
		Binding.Slot = Pair.Key;
		if (const UArenaInventoryItemInstance* Item = FindLifeItem(Inventory, Pair.Key))
		{
			Binding.Grant = Inventory->GetRecordedGrant(Item);
			Binding.ConfigurationRevision = Item->GetConfigurationRevision();
		}
	}
	if (State.SlotBindings == Bindings)
	{
		return false;
	}
	State.SlotBindings = MoveTemp(Bindings);
	return true;
}

bool UArenaProgressionComponent::MatchesCurrentBuild(EArenaTalentSlot Slot) const
{
	const FArenaTalentSlotBinding* Binding = State.FindBinding(Slot);
	const UArenaInventoryManagerComponent* Inventory = GetInventory();
	if (!Binding || !Binding->Grant.IsValid() || !Inventory)
	{
		return false;
	}

	// The inventory can arrive before the snapshot, even when the item's values look unchanged.
	const UArenaInventoryItemInstance* Item = FindAppliedItem(Inventory, Slot, Resolve(Slot));
	return Item && Binding->ConfigurationRevision == Item->GetConfigurationRevision() &&
		Binding->Grant == Inventory->GetRecordedGrant(Item);
}

bool UArenaProgressionComponent::HasBlockedTrainingRefund() const
{
	if (!ProgressionDefinition)
	{
		return false;
	}
	for (FName Id : State.Owned)
	{
		const FArenaTalentNode* Node = ProgressionDefinition->FindNode(Id);
		if (Node && State.IsSlotUnavailable(Node->Slot))
		{
			return true;
		}
	}
	return false;
}

bool UArenaProgressionComponent::CollectPurchasedSlots(TArray<EArenaTalentSlot>& Slots, int64& Cost) const
{
	TArray<FName> Previous;
	Cost = 0;
	for (FName Id : State.Owned)
	{
		const FArenaTalentNode* Node = ProgressionDefinition->FindNode(Id);
		if (!Node || ProgressionDefinition->Evaluate(Id, Previous, MAX_int32) != EArenaPurchaseResult::Available)
		{
			return false;
		}
		Slots.AddUnique(Node->Slot);
		Cost += Node->Cost;
		Previous.Add(Id);
	}
	return true;
}

UArenaInventoryItemInstance* UArenaProgressionComponent::FindLifeItem(const UArenaInventoryManagerComponent* Inventory,
	EArenaTalentSlot Slot) const
{
	const FLifeItem* Record = LifeItems.Find(Slot);
	UArenaInventoryItemInstance* Item = Record ? Record->Instance.Get() : nullptr;
	if (!Item || (Record->AppliedRevision != 0 && Record->AppliedRevision != Item->GetConfigurationRevision()))
	{
		return nullptr;
	}
	return FindAppliedItem(Inventory, Slot, Resolve(Slot)) == Item ? Item : nullptr;
}

bool UArenaProgressionComponent::ReapplyTalents(UArenaInventoryManagerComponent* Inventory)
{
	TGuardValue<bool> Transaction(bApplyingPurchase, true);
	TMap<EArenaTalentSlot, FLifeItem> NewLife;
	for (EArenaTalentSlot Slot : {EArenaTalentSlot::Primary, EArenaTalentSlot::Secondary})
	{
		UArenaInventoryItemInstance* Item = FindAppliedItem(Inventory, Slot, Resolve(Slot, {}));
		if (!Item)
		{
			return false;
		}
		NewLife.FindOrAdd(Slot).Instance = Item;
	}

	TArray<EArenaTalentSlot> Slots;
	int64 Cost = 0;
	if (!CollectPurchasedSlots(Slots, Cost))
	{
		return false;
	}

	TArray<FArenaLoadoutChange, TInlineAllocator<4>> Changes;
	for (EArenaTalentSlot Slot : Slots)
	{
		const FArenaTalentBuild Build = Resolve(Slot);
		if (!Build.Item || (IsGrenadeSlot(Slot) && !Build.Grenade))
		{
			return false;
		}
		Changes.Add(MakeLoadoutChange(Slot, Build, NewLife.FindRef(Slot).Instance.Get()));
	}
	if (!Changes.IsEmpty() && !Inventory->ApplyLoadoutChanges(Changes))
	{
		return false;
	}

	for (int32 Index = 0; Index < Changes.Num(); ++Index)
	{
		FLifeItem& Record = NewLife.FindOrAdd(Slots[Index]);
		Record.Instance = Changes[Index].Item;
		Record.AppliedRevision = Changes[Index].Item->GetConfigurationRevision();
	}
	LifeItems = MoveTemp(NewLife);
	return true;
}

bool UArenaProgressionComponent::HasTrainingAccess() const
{
	const UArenaAbilitySystemComponent* ASC = CastChecked<AArenaPlayerState>(GetOwner())->GetArenaAbilitySystemComponent();
	return ASC && ASC->HasMatchingGameplayTag(ArenaGameplayTags::Gameplay_Progression_CanRefund);
}

bool UArenaProgressionComponent::CanShop() const
{
	if (!ProgressionDefinition || !UArenaAbilitySystemComponent::CanUsePlayerInput(State.Avatar) || State.Avatar->GetPlayerState() != GetOwner())
	{
		return false;
	}
	const UArenaAbilitySystemComponent* ASC = CastChecked<AArenaPlayerState>(GetOwner())->GetArenaAbilitySystemComponent();
	if (!ASC->HasMatchingGameplayTag(ArenaGameplayTags::Gameplay_Progression_CanShop))
	{
		return false;
	}
	if (GetOwner()->HasAuthority())
	{
		return IsScoringPhase(GetWorld());
	}

	// The phase subsystem runs on the server. TDM clients already receive the match start time.
	const AArenaGameState* Game = GetWorld()->GetGameState<AArenaGameState>();
	return HasTrainingAccess() || (Game && Game->HasLocalPlayPhaseStarted());
}

bool UArenaProgressionComponent::CanOpenTalentTree() const
{
	return CanShop() && !State.Avatar->GetArenaAbilitySystemComponent()->IsUsingItemAbility();
}

void UArenaProgressionComponent::HandleElimination(FGameplayTag Channel, const FArenaEliminationMessage& Message)
{
	if (!GetOwner()->HasAuthority() || !ProgressionDefinition || MatchWorld.Get() != GetWorld())
	{
		return;
	}
	if (Message.VictimState == GetOwner() && Message.Victim == State.Avatar)
	{
		++State.Revision;
		Award(Message.Killer ? ProgressionDefinition->DeathAward : 0);
	}
	else if (Message.Killer == GetOwner())
	{
		// Already launched projectiles can score while the killer has no avatar.
		Award(ProgressionDefinition->KillAward);
	}
}

void UArenaProgressionComponent::Award(int32 Amount)
{
	State.Balance += FMath::Clamp(Amount, 0, MAX_int32 - State.Balance);
	NotifyChanged();
}

bool UArenaProgressionComponent::AddTrainingCharge(int32 Amount)
{
	if (!GetOwner()->HasAuthority() || !HasTrainingAccess() || Amount <= 0 || !CanShop())
	{
		return false;
	}

	Award(Amount);
	return true;
}

bool UArenaProgressionComponent::RefundTrainingBuild()
{
	if (!GetOwner()->HasAuthority() || !HasTrainingAccess() || State.Owned.IsEmpty() || !CanShop() ||
		bApplyingPurchase || State.Avatar->GetArenaAbilitySystemComponent()->IsUsingItemAbility())
	{
		return false;
	}

	UArenaInventoryManagerComponent* Inventory = GetInventory();
	if (!Inventory)
	{
		return false;
	}

	TGuardValue<bool> Transaction(bApplyingPurchase, true);
	TArray<EArenaTalentSlot> Slots;
	int64 Refund = 0;
	if (!CollectPurchasedSlots(Slots, Refund) || Refund > MAX_int32 - State.Balance)
	{
		return false;
	}

	TArray<FArenaLoadoutChange, TInlineAllocator<4>> Changes;
	for (EArenaTalentSlot Slot : Slots)
	{
		UArenaInventoryItemInstance* Item = FindLifeItem(Inventory, Slot);
		if (!Item || LifeItems.FindChecked(Slot).AppliedRevision == 0)
		{
			return false;
		}

		FArenaLoadoutChange& Change = Changes.AddDefaulted_GetRef();
		Change.Slot = UArenaProgressionDefinition::GetSlotTag(Slot);
		Change.Item = Item;
		Change.Definition = Item->GetItemDef();
		Change.Action = IsGrenadeSlot(Slot) ? EArenaLoadoutAction::Reset : EArenaLoadoutAction::Remove;
	}
	if (!Inventory->ApplyLoadoutChanges(Changes))
	{
		return false;
	}

	for (EArenaTalentSlot Slot : Slots)
	{
		if (IsGrenadeSlot(Slot))
		{
			LifeItems.FindChecked(Slot).AppliedRevision = 0;
		}
		else
		{
			LifeItems.Remove(Slot);
		}
	}
	State.Owned.Reset();
	RefreshSlotBindings(Inventory);
	++State.Revision;
	Award(static_cast<int32>(Refund));
	return true;
}

EArenaPurchaseResult UArenaProgressionComponent::Purchase(FName Id, uint32 Revision, AArenaCharacter* Avatar)
{
	if (!GetOwner()->HasAuthority() || !CanShop())
	{
		return EArenaPurchaseResult::Locked;
	}
	if (Avatar != State.Avatar || Revision != State.Revision)
	{
		return EArenaPurchaseResult::Stale;
	}

	const EArenaPurchaseResult Result = ProgressionDefinition->Evaluate(Id, State.Owned, State.Balance);
	if (Result != EArenaPurchaseResult::Available)
	{
		return Result;
	}

	if (bApplyingPurchase || Avatar->GetArenaAbilitySystemComponent()->IsUsingItemAbility())
	{
		return EArenaPurchaseResult::Busy;
	}

	TGuardValue<bool> Transaction(bApplyingPurchase, true);
	const FArenaTalentNode* Node = ProgressionDefinition->FindNode(Id);
	UArenaInventoryManagerComponent* Inventory = GetInventory();
	if (!Inventory || !Node || Node->Cost <= 0)
	{
		return EArenaPurchaseResult::InvalidLoadout;
	}

	// Resolve the proposed purchase without exposing it to other systems before the grant succeeds.
	TArray<FName> Proposed = State.Owned;
	Proposed.Add(Id);
	const FArenaTalentBuild Next = Resolve(Node->Slot, Proposed);
	UArenaInventoryItemInstance* Current = nullptr;
	if (Node->Item)
	{
		if (IsGrenadeSlot(Node->Slot) || LifeItems.Contains(Node->Slot) || Next.Item != Node->Item)
		{
			return EArenaPurchaseResult::InvalidLoadout;
		}
	}
	else
	{
		Current = FindLifeItem(Inventory, Node->Slot);
		if (!Current || Current->GetItemDef() != Next.Item)
		{
			return EArenaPurchaseResult::InvalidLoadout;
		}
	}

	FArenaLoadoutChange Change = MakeLoadoutChange(Node->Slot, Next, Current);
	if (!Inventory->ApplyLoadoutChanges(MakeArrayView(&Change, 1)))
	{
		return EArenaPurchaseResult::InvalidLoadout;
	}

	FLifeItem& Record = LifeItems.FindOrAdd(Node->Slot);
	Record.Instance = Change.Item;
	Record.AppliedRevision = Change.Item->GetConfigurationRevision();
	State.Owned = MoveTemp(Proposed);
	RefreshSlotBindings(Inventory);
	State.Balance -= Node->Cost;
	++State.Revision;
	NotifyChanged();
	return EArenaPurchaseResult::Purchased;
}

void UArenaProgressionComponent::RequestPurchase(FName Id)
{
	if (!GetOwner()->HasAuthority() && State.Avatar && ProgressionDefinition && ProgressionDefinition->FindNode(Id))
	{
		PendingRequests.Add({Id, State.Revision, State.Avatar.Get()});
	}
	ServerPurchase(Id, State.Revision, State.Avatar);
}

void UArenaProgressionComponent::ServerPurchase_Implementation(FName Id, uint32 Revision, AArenaCharacter* Avatar)
{
	const EArenaPurchaseResult Result = Purchase(Id, Revision, Avatar);
	// A rejection must identify the original request, even when the server is already on a newer revision.
	ClientPurchaseResult(Id, Result, Result == EArenaPurchaseResult::Purchased ? State.Revision : Revision);
}

void UArenaProgressionComponent::ClientPurchaseResult_Implementation(FName Id, EArenaPurchaseResult Result, uint32 Revision)
{
	if (Result != EArenaPurchaseResult::Purchased)
	{
		const int32 Index = PendingRequests.IndexOfByPredicate([Id, Revision](const FPendingRequest& Request)
		{
			return Request.Id == Id && Request.Revision == Revision;
		});
		if (Index != INDEX_NONE)
		{
			PendingRequests.RemoveAt(Index);
		}
	}
	else if (Revision > State.Revision)
	{
		// A reliable response can beat owner-only property replication.
		PendingReceipts.Emplace(Id, Revision);
		return;
	}
	else if (!State.Owned.Contains(Id))
	{
		// The training station can refund the purchase before its confirmation arrives.
		Result = EArenaPurchaseResult::Stale;
	}
	// The same node may have been requested again after a refund and a newer snapshot.
	if (!PendingRequests.ContainsByPredicate([Id, Revision](const FPendingRequest& Request)
	{
		return Request.Id == Id && Request.Revision > Revision;
	}))
	{
		OnPurchaseCompleted.Broadcast(Id, Result);
	}
}

void UArenaProgressionComponent::NotifyChanged()
{
	GetOwner()->ForceNetUpdate();
	OnRep_State();
}

void UArenaProgressionComponent::OnRep_State()
{
	// A newer snapshot has either committed the request or made it impossible to commit at its old revision.
	PendingRequests.RemoveAll([this](const FPendingRequest& Request)
	{
		return !State.Avatar || Request.Avatar.Get() != State.Avatar || Request.Revision != State.Revision;
	});
	OnChanged.Broadcast();
	while (!PendingReceipts.IsEmpty() && State.Revision >= PendingReceipts[0].Value)
	{
		// Replication may coalesce a purchase and a training reset into a single snapshot.
		const FName Id = PendingReceipts[0].Key;
		PendingReceipts.RemoveAt(0);
		OnPurchaseCompleted.Broadcast(Id, State.Owned.Contains(Id) ? EArenaPurchaseResult::Purchased : EArenaPurchaseResult::Stale);
	}
}
