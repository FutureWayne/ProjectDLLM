// Copyright Ludens Studio. All Rights Reserved.

#include "UI/Widget/ArenaTalentScreen.h"

#include "Abilities/GameplayAbility.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "ArenaGameplayTags.h"
#include "Blueprint/WidgetTree.h"
#include "Character/ArenaCharacter.h"
#include "Character/ArenaHealthComponent.h"
#include "CommonInputSubsystem.h"
#include "CommonInputTypeEnum.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Containers/ContainerAllocationPolicies.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "EnhancedInputSubsystems.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "GameState/ArenaGameState.h"
#include "InputCoreTypes.h"
#include "Inventory/ArenaInventoryItemDefinition.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/ArenaInventoryManagerComponent.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "Messaging/CommonGameDialog.h"
#include "Player/ArenaPlayerState.h"
#include "Player/ArenaProgressionComponent.h"
#include "PrimaryGameLayout.h"
#include "TimerManager.h"
#include "UI/ArenaCombatInput.h"
#include "UI/ArenaMenuNavButton.h"
#include "UI/ArenaUIMessaging.h"

#define LOCTEXT_NAMESPACE "ArenaTalentScreen"

namespace
{
	FText GetSlotKey(APlayerController* Player, EArenaTalentSlot Slot)
	{
		switch (Slot)
		{
		case EArenaTalentSlot::Primary:
			return ArenaCombatInput::GetKeyLabel(Player, ArenaGameplayTags::InputTag_GrenadePrimary);
		case EArenaTalentSlot::Secondary:
			return ArenaCombatInput::GetKeyLabel(Player, ArenaGameplayTags::InputTag_GrenadeSpecial);
		case EArenaTalentSlot::Mobility:
			return ArenaCombatInput::GetKeyLabel(Player, ArenaGameplayTags::InputTag_Mobility);
		case EArenaTalentSlot::Deployment:
			return ArenaCombatInput::GetKeyLabel(Player, ArenaGameplayTags::InputTag_Deploy);
		default:
			return FText::GetEmpty();
		}
	}

	FText DescribeTalent(APlayerController* Player, const FArenaTalentNode& Node)
	{
		return FText::FormatNamed(Node.Description, TEXT("Key"), GetSlotKey(Player, Node.Slot));
	}

	FText Explain(EArenaPurchaseResult Result)
	{
		switch (Result)
		{
		case EArenaPurchaseResult::Available:
			return LOCTEXT("Available", "Available");
		case EArenaPurchaseResult::Purchased:
			return LOCTEXT("Success", "Purchased");
		case EArenaPurchaseResult::Owned:
			return LOCTEXT("Owned", "Owned");
		case EArenaPurchaseResult::Excluded:
			return LOCTEXT("Excluded", "Other path chosen");
		case EArenaPurchaseResult::Prerequisite:
			return LOCTEXT("Prerequisite", "Prerequisite");
		case EArenaPurchaseResult::Insufficient:
			return LOCTEXT("Short", "Low charge");
		case EArenaPurchaseResult::Locked:
			return LOCTEXT("Locked", "Locked");
		case EArenaPurchaseResult::Stale:
			return LOCTEXT("Stale", "Loadout changed. Select again.");
		case EArenaPurchaseResult::Busy:
			return LOCTEXT("Busy", "Finish your current action first.");
		default:
			return LOCTEXT("Unknown", "Unavailable. No charge spent.");
		}
	}

	enum class ESlotState : uint8
	{
		Syncing,
		Empty,
		External,
		Modified,
		Equipped
	};

	struct FSlotView
	{
		ESlotState State = ESlotState::Syncing;
		const UArenaInventoryItemInstance* Item = nullptr;
	};

	FSlotView ReadSlot(const UArenaProgressionComponent& Shop, const UArenaInventoryManagerComponent* Inventory, EArenaTalentSlot Slot)
	{
		if (!Inventory)
		{
			return {};
		}

		const FArenaTalentBuild Build = Shop.Resolve(Slot);
		const UArenaInventoryItemInstance* Item = Inventory->FindItemInSlot(UArenaProgressionDefinition::GetSlotTag(Slot));
		if (Shop.GetSnapshot().IsSlotUnavailable(Slot))
		{
			// This survives closing the screen, replacing the item or restoring its old values.
			return {ESlotState::Modified, Item};
		}
		if (!Item)
		{
			// An unresolved entry could occupy any apparently empty slot.
			const TArray<UArenaInventoryItemInstance*> Items = Inventory->GetAllItems();
			if (Build.Item || (Items.IsEmpty() && !Inventory->GetOwner()->HasAuthority()))
			{
				return {};
			}
			const bool bWaitingForDefinition = Items.ContainsByPredicate([](const UArenaInventoryItemInstance* Entry)
			{
				return !IsValid(Entry) || !Entry->GetItemDef();
			});
			return {bWaitingForDefinition ? ESlotState::Syncing : ESlotState::Empty};
		}
		if (!Item->GetItemDef() || !Item->GetConfigurationRevision())
		{
			return {};
		}

		if (Build.Item != Item->GetItemDef())
		{
			return {ESlotState::External, Item};
		}
		if (!Shop.MatchesCurrentBuild(Slot))
		{
			// The snapshot, inventory entry, item settings and GAS grant can arrive separately.
			return {};
		}
		return {ESlotState::Equipped, Item};
	}

	FText GetItemName(const UArenaInventoryItemInstance& Item, const UArenaProgressionDefinition& Talents)
	{
		const auto* Loadout = Item.FindFragmentByClass<UInventoryFragment_LoadoutItemData>();
		const auto* Definition = Item.GetItemDef().GetDefaultObject();
		if (Definition)
		{
			const FText DisplayName = Loadout ? Loadout->GetItemDisplayText() : Definition->DisplayName;
			if (!DisplayName.IsEmptyOrWhitespace())
			{
				return DisplayName;
			}
		}
		for (const FArenaTalentNode& Node : Talents.Nodes)
		{
			if (Node.Item == Item.GetItemDef())
			{
				return Node.Title;
			}
		}
		return LOCTEXT("UnnamedItem", "Unnamed item");
	}

	struct FNodeStatus
	{
		EArenaPurchaseResult Result;
		FText Label;
		FName Conflict = NAME_None;
	};

	/** Share slot lookups within one refresh. Each user action reads the current inventory again. */
	class FTalentKitView
	{
	public:
		FTalentKitView(const UArenaProgressionComponent& InShop, const UArenaInventoryManagerComponent* InInventory)
			: Shop(InShop)
			, Inventory(InInventory)
		{
		}

		FText DescribeSlot(EArenaTalentSlot Slot);
		FNodeStatus EvaluateNode(FName Id);

	private:
		FSlotView GetSlot(EArenaTalentSlot Slot)
		{
			if (const FSlotView* View = Slots.Find(Slot))
			{
				return *View;
			}
			return Slots.Add(Slot, ReadSlot(Shop, Inventory, Slot));
		}

		const UArenaProgressionComponent& Shop;
		const UArenaInventoryManagerComponent* Inventory;
		TMap<EArenaTalentSlot, FSlotView, TInlineSetAllocator<4>> Slots;
	};

	FText FTalentKitView::DescribeSlot(EArenaTalentSlot Slot)
	{
		const FSlotView View = GetSlot(Slot);
		switch (View.State)
		{
		case ESlotState::Syncing:
			return LOCTEXT("Syncing", "Syncing");
		case ESlotState::Empty:
			return LOCTEXT("Empty", "Empty");
		case ESlotState::Modified:
			if (!View.Item || !View.Item->GetItemDef())
			{
				return LOCTEXT("Empty", "Empty");
			}
			[[fallthrough]];
		case ESlotState::External:
			return FText::Format(LOCTEXT("External", "{0} (external)"), GetItemName(*View.Item, *Shop.GetDefinition()));
		default:
			break;
		}

		FText Talents;
		for (FName Id : Shop.GetSnapshot().Owned)
		{
			const FArenaTalentNode* Node = Shop.GetDefinition()->FindNode(Id);
			if (Node && Node->Slot == Slot)
			{
				const bool bReplaceTier = Slot <= EArenaTalentSlot::Secondary && !Node->Route.IsNone();
				Talents = Talents.IsEmpty() || bReplaceTier ? Node->Title :
					FText::Format(LOCTEXT("Pair", "{0} · {1}"), Talents, Node->Title);
			}
		}
		return Talents.IsEmpty() ? GetItemName(*View.Item, *Shop.GetDefinition()) : Talents;
	}

	FNodeStatus FTalentKitView::EvaluateNode(FName Id)
	{
		const FArenaProgressionSnapshot& State = Shop.GetSnapshot();
		const UArenaProgressionDefinition& Definition = *Shop.GetDefinition();
		FName Conflict;
		const EArenaPurchaseResult Result = Definition.Evaluate(Id, State.Owned, State.Balance, &Conflict);
		if (Result == EArenaPurchaseResult::Available || Result == EArenaPurchaseResult::Insufficient)
		{
			const FArenaTalentNode& Node = *Definition.FindNode(Id);
			const FSlotView View = GetSlot(Node.Slot);
			if (View.State == ESlotState::Syncing)
			{
				return {EArenaPurchaseResult::InvalidLoadout, LOCTEXT("Syncing", "Syncing")};
			}
			if (View.State == ESlotState::Modified)
			{
				return {EArenaPurchaseResult::InvalidLoadout, LOCTEXT("ExternalEdit", "Changed")};
			}
			if (View.State == ESlotState::External || (Node.Item && View.Item))
			{
				return {EArenaPurchaseResult::InvalidLoadout, LOCTEXT("Occupied", "Slot occupied")};
			}
			if (!Node.Item && !View.Item)
			{
				return {EArenaPurchaseResult::InvalidLoadout, LOCTEXT("Empty", "Empty")};
			}
		}
		return {Result, Explain(Result), Conflict};
	}
}

void UArenaProgressionHint::NativeConstruct()
{
	Super::NativeConstruct();
	// This widget sits directly in the viewport, outside the layout that follows ShowHUD.
	RootLayout = UPrimaryGameLayout::GetPrimaryGameLayout(GetOwningPlayer());
	if (RootLayout.IsValid())
	{
		RootLayout->OnNativeVisibilityChanged.AddWeakLambda(this, [this](ESlateVisibility)
		{
			SetHUDVisible(RootLayout->IsVisible());
		});
	}
	SetHUDVisible(!RootLayout.IsValid() || RootLayout->IsVisible());
	StartObserving();
}

void UArenaProgressionHint::NativeDestruct()
{
	if (RootLayout.IsValid())
	{
		RootLayout->OnNativeVisibilityChanged.RemoveAll(this);
	}
	RootLayout.Reset();
	StopObserving();
	Super::NativeDestruct();
}

void UArenaProgressionHint::SetPlayerState(AArenaPlayerState* Player)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ActivationRefresh);
	}
	ActivationRefresh.Invalidate();
	if (Source.IsValid())
	{
		Source->OnChanged.RemoveAll(this);
	}
	if (ObservedASC.IsValid())
	{
		ObservedASC->UnregisterGameplayTagEvent(ShopHandle, ArenaGameplayTags::Gameplay_Progression_CanShop);
		ObservedASC->UnregisterGameplayTagEvent(RefundHandle, ArenaGameplayTags::Gameplay_Progression_CanRefund);
		ObservedASC->AbilityActivatedCallbacks.Remove(ActivatedHandle);
		ObservedASC->AbilityEndedCallbacks.Remove(EndedHandle);
	}
	ObservedASC.Reset();
	Super::SetPlayerState(Player);
	Source = Player ? Player->FindComponentByClass<UArenaProgressionComponent>() : nullptr;
	if (Source.IsValid())
	{
		Source->OnChanged.AddWeakLambda(this, [this]() { Refresh(); });
		ObservedASC = Player->GetArenaAbilitySystemComponent();
		const auto RefreshHint = [this](FGameplayTag, int32) { Refresh(); };
		// The owning client can receive the talent cue before the shop permission.
		ShopHandle = ObservedASC->RegisterGameplayTagEvent(ArenaGameplayTags::Gameplay_Progression_CanShop).AddWeakLambda(this, RefreshHint);
		RefundHandle = ObservedASC->RegisterGameplayTagEvent(ArenaGameplayTags::Gameplay_Progression_CanRefund).AddWeakLambda(this, RefreshHint);
		ActivatedHandle = ObservedASC->AbilityActivatedCallbacks.AddWeakLambda(this, [this](UGameplayAbility*)
		{
			// GAS increments the spec's active count after broadcasting activation.
			UWorld* World = GetWorld();
			if (World && !World->GetTimerManager().IsTimerActive(ActivationRefresh))
			{
				ActivationRefresh = World->GetTimerManager().SetTimerForNextTick(this, &ThisClass::Refresh);
			}
		});
		EndedHandle = ObservedASC->AbilityEndedCallbacks.AddWeakLambda(this, [this](UGameplayAbility*) { Refresh(); });
	}
}

FText UArenaProgressionHint::GetHint(const AArenaCharacter* Character) const
{
	// The HUD already presents time-sensitive combat actions in this slot.
	if (!Source.IsValid() || !Source->GetDefinition() || Source->GetSnapshot().Avatar != Character ||
		!Super::GetHint(Character).IsEmpty())
	{
		return FText::GetEmpty();
	}

	const FText Balance = FText::AsNumber(Source->GetSnapshot().Balance);
	if (!Source->CanOpenTalentTree())
	{
		return FText::Format(LOCTEXT("BalanceOnly", "Charge  {0}"), Balance);
	}

	const FText Key = ArenaCombatInput::GetKeyLabel(GetOwningPlayer(), ArenaGameplayTags::InputTag_OpenLoadoutMenu);
	const bool bTraining = Source->HasTrainingAccess();
	if (bTraining && Source->HasBlockedTrainingRefund())
	{
		return FText::Format(LOCTEXT("GymRefundBlocked", "CP {0} · {1} Talents · Respawn to refund"), Balance, Key);
	}
	const FText Tip = bTraining
		? FText::Format(LOCTEXT("GymHint", "{0} Talents   ·   Touch orbs"), Key)
		: FText::Format(LOCTEXT("OpenMenu", "{0}  Open talents"), Key);
	return FText::Format(LOCTEXT("Hint", "Charge  {0}     /     {1}"), Balance, Tip);
}

void UArenaProgressionHint::PresentHint_Implementation(const FText& Text)
{
	ProgressionText->SetText(Text);
}

UArenaTalentScreen::UArenaTalentScreen(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputConfig = EArenaWidgetInputMode::Menu;
	bIsBackHandler = true;
	bIsBackActionDisplayedInActionBar = true;
	bSupportsActivationFocus = true;
}

bool UArenaTalentScreen::CanOpenFor(const APlayerController* Controller) const
{
	const AArenaPlayerState* Player = Controller ? Controller->GetPlayerState<AArenaPlayerState>() : nullptr;
	const UArenaProgressionComponent* Shop = Player ? Player->FindComponentByClass<UArenaProgressionComponent>() : nullptr;
	return Shop && Shop->CanOpenTalentTree();
}

void UArenaTalentScreen::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(true);
	ExitButton->SetNavMetadata(FText::GetEmpty(), LOCTEXT("Exit", "Back to combat"), FText::GetEmpty(), false);
	ExitButton->OnClicked().AddUObject(this, &ThisClass::CloseShop);

	WidgetTree->ForEachWidget([this](UWidget* Widget)
	{
		FString Name = Widget->GetName();
		UArenaMenuNavButton* Button = Cast<UArenaMenuNavButton>(Widget);
		if (Button && Name.RemoveFromStart(TEXT("Node_")))
		{
			const FName Id(*Name);
			Buttons.Add(Id, Button);
			Button->OnHovered().AddUObject(this, &ThisClass::Inspect, Id);
			Button->OnFocusReceived().AddUObject(this, &ThisClass::Inspect, Id);
			Button->OnClicked().AddUObject(this, &ThisClass::SelectNode, Id);
		}
	});
}

void UArenaTalentScreen::NativeOnActivated()
{
	Super::NativeOnActivated();
	UnbindSource();
	const AArenaPlayerState* Player = GetOwningPlayerState<AArenaPlayerState>();
	Source = Player ? Player->FindComponentByClass<UArenaProgressionComponent>() : nullptr;
	if (!Source.IsValid() || !Source->CanShop() || !GetOwningPlayer())
	{
		CloseShop();
		return;
	}

	Source->OnChanged.AddUObject(this, &ThisClass::Refresh);
	Source->OnPurchaseCompleted.AddUObject(this, &ThisClass::ReceiveResult);
	// Access, death and possession can change before a new purchase snapshot reaches the owner.
	ObservedASC = Player->GetArenaAbilitySystemComponent();
	const auto RefreshAccess = [this](FGameplayTag, int32) { Refresh(); };
	ShopHandle = ObservedASC->RegisterGameplayTagEvent(ArenaGameplayTags::Gameplay_Progression_CanShop).AddWeakLambda(this, RefreshAccess);
	InputHandle = ObservedASC->RegisterGameplayTagEvent(TAG_Gameplay_AbilityInputBlocked).AddWeakLambda(this, RefreshAccess);
	ObservedASC->OnCombatActionChanged.AddUObject(this, &ThisClass::Refresh);
	ObservedController = GetOwningPlayer();
	if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetOwningLocalPlayer()))
	{
		Input->ControlMappingsRebuiltDelegate.AddUniqueDynamic(this, &ThisClass::Refresh);
	}
	if (auto* CommonInput = UCommonInputSubsystem::Get(GetOwningLocalPlayer()))
	{
		InputMethodHandle = CommonInput->OnInputMethodChangedNative.AddWeakLambda(this, [this](ECommonInputType) { Refresh(); });
	}
	ObservedController->OnPossessedPawnChanged.AddUniqueDynamic(this, &ThisClass::HandlePawnChanged);
	ObservedInventory = ObservedController->FindComponentByClass<UArenaInventoryManagerComponent>();
	if (ObservedInventory.IsValid() && UGameplayMessageSubsystem::HasInstance(this))
	{
		InventoryListener = UGameplayMessageSubsystem::Get(this).RegisterListener<FArenaInventoryChangeMessage>(
			FGameplayTag::RequestGameplayTag(TEXT("Arena.Inventory.Message.StackChanged")), this, &ThisClass::HandleInventoryChanged);
	}
	ObservedHealth = UArenaHealthComponent::FindHealthComponent(ObservedController->GetPawn());
	if (ObservedHealth.IsValid())
	{
		ObservedHealth->OnDeathStarted.AddUniqueDynamic(this, &ThisClass::HandleDeath);
	}
	ObservedGame = GetWorld()->GetGameState<AArenaGameState>();
	if (ObservedGame.IsValid())
	{
		ObservedGame->OnMatchFinaleStageChanged.AddWeakLambda(this, [this](EArenaMatchFinaleStage, EArenaMatchFinaleStage)
		{
			Refresh();
		});
	}
	if (Source->HasTrainingAccess())
	{
		ResultText->SetText(LOCTEXT("GymInstructions", "Select a talent to view details and confirm your purchase."));
		if (UTextBlock* Scope = Cast<UTextBlock>(GetWidgetFromName(TEXT("MenuScope"))))
		{
			Scope->SetText(LOCTEXT("GymScope", "COMBAT GYM   //   TALENTS"));
		}
	}
	else
	{
		ResultText->SetText(LOCTEXT("Instructions", "Select a talent to see details and buy it. Leaving spawn closes this menu."));
	}
	Refresh();
}

void UArenaTalentScreen::HandleInventoryChanged(FGameplayTag Channel, const FArenaInventoryChangeMessage& Message)
{
	// Definition-ready notifications have zero delta. A removal can have no remaining instance.
	if (ObservedInventory.IsValid() && Message.InventoryOwner == ObservedInventory.Get())
	{
		// A fast-array revision can arrive just before the item's configuration in the same bunch.
		UWorld* World = GetWorld();
		if (Message.Delta == 0 && World && !World->GetTimerManager().IsTimerActive(InventoryRefresh))
		{
			InventoryRefresh = World->GetTimerManager().SetTimerForNextTick(this, &ThisClass::Refresh);
		}
		Refresh();
	}
}

void UArenaTalentScreen::Refresh()
{
	if (!Source.IsValid() || !Source->CanShop())
	{
		CloseShop();
		return;
	}

	const FArenaProgressionSnapshot& State = Source->GetSnapshot();
	BalanceText->SetText(FText::AsNumber(State.Balance));
	FTalentKitView Kit(*Source, ObservedInventory.Get());
	const auto UpdateBinding = [this, &Kit](EArenaTalentSlot TalentSlot, UTextBlock* KeyLabel)
	{
		const FText Key = GetSlotKey(GetOwningPlayer(), TalentSlot);
		KeyLabel->SetText(Key);
		return FText::Format(LOCTEXT("SlotBinding", "{0}  {1}"), Key, Kit.DescribeSlot(TalentSlot));
	};
	KitText->SetText(FText::Format(LOCTEXT("Equipped", "{0}     /     {1}     /     {2}     /     {3}"),
		UpdateBinding(EArenaTalentSlot::Primary, PrimaryKey), UpdateBinding(EArenaTalentSlot::Secondary, SecondaryKey),
		UpdateBinding(EArenaTalentSlot::Mobility, MobilityKey), UpdateBinding(EArenaTalentSlot::Deployment, DeploymentKey)));
	if (UTextBlock* Rule = Cast<UTextBlock>(GetWidgetFromName(TEXT("ScoreRule"))))
	{
		Rule->SetText(FText::Format(Source->HasTrainingAccess() ?
			LOCTEXT("GymAwards", "Moving target +{0}     /     Touch orbs to recharge     /     Shared by all trees") :
			LOCTEXT("Awards", "Kill +{0}     /     Death to enemy +{1}     /     Shared by all trees"),
			FText::AsNumber(Source->GetDefinition()->KillAward), FText::AsNumber(Source->GetDefinition()->DeathAward)));
	}
	if (Source->HasTrainingAccess())
	{
		if (UTextBlock* Rules = Cast<UTextBlock>(GetWidgetFromName(TEXT("MatchRules"))))
		{
			Rules->SetText(Source->HasBlockedTrainingRefund() ?
				LOCTEXT("GymRulesBlocked", "Loadout changed. Respawn before using RESET for a refund.") :
				LOCTEXT("GymRules", "Stand on RESET for 1 second to refund spent charge."));
		}
	}
	FName FirstAvailable;
	for (const FArenaTalentNode& Node : Source->GetDefinition()->Nodes)
	{
		UArenaMenuNavButton* Button = Buttons.FindRef(Node.Id).Get();
		if (!Button)
		{
			continue;
		}
		const FNodeStatus Status = Kit.EvaluateNode(Node.Id);
		if (Status.Result == EArenaPurchaseResult::Available && FirstAvailable.IsNone())
		{
			FirstAvailable = Node.Id;
		}
		if (Confirming == Node.Id && Status.Result != EArenaPurchaseResult::Available)
		{
			CloseConfirmation();
			ResultText->SetText(Status.Label);
		}
		const FText Caption = FText::Format(LOCTEXT("Status", "{0} CP   /   {1}"), FText::AsNumber(Node.Cost), Status.Label);
		// The compact shared NavBlade intentionally collapses its subtitle.
		if (UTextBlock* Label = Cast<UTextBlock>(GetWidgetFromName(FName(*(TEXT("Caption_") + Node.Id.ToString())))))
		{
			Label->SetText(Caption);
		}
		Button->SetNavMetadata(FText::GetEmpty(), Node.Title, Caption, false);
		Button->SetBusy(Pending == Node.Id, LOCTEXT("Pending", "Confirming"));
		PresentNode(Cast<UImage>(GetWidgetFromName(FName(*(TEXT("Status_") + Node.Id.ToString())))),
			Status.Result == EArenaPurchaseResult::Owned, Status.Result == EArenaPurchaseResult::Available);
	}

	if (!Source->GetDefinition()->FindNode(Selected))
	{
		Selected = FirstAvailable.IsNone() ? Source->GetDefinition()->Nodes[0].Id : FirstAvailable;
	}
	Inspect(Selected);
}

void UArenaTalentScreen::Inspect(FName Id)
{
	if (!Source.IsValid() || !Source->GetDefinition())
	{
		return;
	}
	const FArenaProgressionSnapshot& State = Source->GetSnapshot();
	const FArenaTalentNode* Node = Source->GetDefinition()->FindNode(Id);
	if (!Node)
	{
		return;
	}

	Selected = Id;
	FocusTarget = Buttons.FindRef(Id);
	const FNodeStatus Status = FTalentKitView(*Source, ObservedInventory.Get()).EvaluateNode(Id);
	FText Reason = Status.Label;
	if (Status.Result == EArenaPurchaseResult::InvalidLoadout && State.IsSlotUnavailable(Node->Slot))
	{
		Reason = LOCTEXT("ExternalEditDetail", "Loadout changed. Respawn to upgrade.");
	}
	else if (Status.Result == EArenaPurchaseResult::Prerequisite)
	{
		TArray<FText> Needs;
		for (FName Parent : Node->RequiresAny)
		{
			if (const FArenaTalentNode* Required = Source->GetDefinition()->FindNode(Parent))
			{
				Needs.Add(Required->Title);
			}
		}
		Reason = FText::Format(LOCTEXT("Requires", "First buy {0}"), FText::Join(LOCTEXT("Or", " or "), Needs));
	}
	else if (const FArenaTalentNode* Chosen = Source->GetDefinition()->FindNode(Status.Conflict))
	{
		FText Choice = LOCTEXT("Chosen", "You chose {0}. This choice lasts all match.");
		if (Source->HasTrainingAccess())
		{
			Choice = Source->HasBlockedTrainingRefund() ? LOCTEXT("GymChosenBlocked", "You chose {0}. Respawn to refund.") :
				LOCTEXT("GymChosen", "You chose {0}. Use RESET to refund.");
		}
		Reason = FText::Format(Choice, Chosen->Title);
	}
	else if (Status.Result == EArenaPurchaseResult::Insufficient)
	{
		Reason = FText::Format(LOCTEXT("Need", "Need {0} more charge"), FText::AsNumber(Node->Cost - State.Balance));
	}

	DetailTitle->SetText(FText::Format(LOCTEXT("Details", "{0}   /   {1} CP   /   {2}"),
		Node->Title, FText::AsNumber(Node->Cost), Reason));
	DetailText->SetText(DescribeTalent(GetOwningPlayer(), *Node));
}

void UArenaTalentScreen::SelectNode(FName Id)
{
	Inspect(Id);
	if (!Source.IsValid() || !Source->CanShop() || !Pending.IsNone() || Dialog.IsValid())
	{
		return;
	}

	const FArenaProgressionSnapshot& State = Source->GetSnapshot();
	const FNodeStatus Status = FTalentKitView(*Source, ObservedInventory.Get()).EvaluateNode(Id);
	if (Status.Result != EArenaPurchaseResult::Available)
	{
		const FArenaTalentNode* Node = Source->GetDefinition()->FindNode(Id);
		ResultText->SetText(Node && Status.Result == EArenaPurchaseResult::InvalidLoadout && State.IsSlotUnavailable(Node->Slot) ?
			LOCTEXT("ExternalEditResult", "Item changed or replaced. No charge spent.") : Status.Label);
		return;
	}

	UArenaUIMessaging* Messaging = GetOwningLocalPlayer()->GetSubsystem<UArenaUIMessaging>();
	if (!Messaging)
	{
		return;
	}
	const FArenaTalentNode* Node = Source->GetDefinition()->FindNode(Id);
	FText Body = LOCTEXT("ConfirmBody", "{0}\nSpend {1} charge and keep {2}. This choice lasts all match.");
	if (Source->HasTrainingAccess())
	{
		Body = Source->HasBlockedTrainingRefund() ?
			LOCTEXT("GymConfirmBlocked", "{0}\nSpend {1} charge and keep {2}. Respawn before using RESET.") :
			LOCTEXT("GymConfirmBody", "{0}\nSpend {1} charge and keep {2}. Use RESET for a refund.");
	}
	UCommonGameDialogDescriptor* Descriptor = UCommonGameDialogDescriptor::CreateConfirmationYesNo(
		FText::Format(LOCTEXT("Confirm", "Unlock  {0}"), Node->Title),
		FText::Format(Body, DescribeTalent(GetOwningPlayer(), *Node),
			FText::AsNumber(Node->Cost), FText::AsNumber(State.Balance - Node->Cost)));
	Descriptor->ButtonActions[0].OptionalDisplayText = LOCTEXT("Buy", "Confirm purchase");
	Descriptor->ButtonActions[1].OptionalDisplayText = LOCTEXT("Cancel", "Cancel");
	Confirming = Id;
	Dialog = Messaging->ShowTrackedConfirmation(Descriptor,
		FCommonMessagingResultDelegate::CreateWeakLambda(this, [this, Id, Revision = State.Revision](ECommonMessagingResult Result)
	{
		if (Confirming != Id)
		{
			return;
		}
		Dialog.Reset();
		Confirming = NAME_None;
		if (!IsActivated() || !Source.IsValid() || !Source->CanShop() || Result != ECommonMessagingResult::Confirmed)
		{
			return;
		}
		const FNodeStatus Current = FTalentKitView(*Source, ObservedInventory.Get()).EvaluateNode(Id);
		const bool bStale = Source->GetSnapshot().Revision != Revision;
		if (bStale || Current.Result != EArenaPurchaseResult::Available)
		{
			ResultText->SetText(bStale ? Explain(EArenaPurchaseResult::Stale) : Current.Label);
			Refresh();
			return;
		}
		Pending = Id;
		Refresh();
		Source->RequestPurchase(Id);
	}));
}

void UArenaTalentScreen::ReceiveResult(FName Id, EArenaPurchaseResult Result)
{
	if (Id == Pending && Source.IsValid())
	{
		Pending = NAME_None;
		const FArenaTalentNode* Node = Source->GetDefinition()->FindNode(Id);
		ResultText->SetText(Node ? FText::Format(LOCTEXT("Result", "{0}   /   {1}"), Node->Title, Explain(Result)) : Explain(Result));
		Refresh();
	}
}

void UArenaTalentScreen::UnbindSource()
{
	if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetOwningLocalPlayer()))
	{
		Input->ControlMappingsRebuiltDelegate.RemoveDynamic(this, &ThisClass::Refresh);
	}
	if (auto* CommonInput = UCommonInputSubsystem::Get(GetOwningLocalPlayer()))
	{
		CommonInput->OnInputMethodChangedNative.Remove(InputMethodHandle);
	}
	InputMethodHandle.Reset();
	InventoryListener.Unregister();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(InventoryRefresh);
	}
	InventoryRefresh.Invalidate();
	ObservedInventory.Reset();
	if (ObservedASC.IsValid())
	{
		ObservedASC->UnregisterGameplayTagEvent(ShopHandle, ArenaGameplayTags::Gameplay_Progression_CanShop);
		ObservedASC->UnregisterGameplayTagEvent(InputHandle, TAG_Gameplay_AbilityInputBlocked);
		ObservedASC->OnCombatActionChanged.RemoveAll(this);
	}
	ObservedASC.Reset();
	if (ObservedController.IsValid())
	{
		ObservedController->OnPossessedPawnChanged.RemoveDynamic(this, &ThisClass::HandlePawnChanged);
	}
	ObservedController.Reset();
	if (ObservedHealth.IsValid())
	{
		ObservedHealth->OnDeathStarted.RemoveDynamic(this, &ThisClass::HandleDeath);
	}
	ObservedHealth.Reset();
	if (ObservedGame.IsValid())
	{
		ObservedGame->OnMatchFinaleStageChanged.RemoveAll(this);
	}
	ObservedGame.Reset();
	if (Source.IsValid())
	{
		Source->OnChanged.RemoveAll(this);
		Source->OnPurchaseCompleted.RemoveAll(this);
	}
	Source.Reset();
	Pending = NAME_None;
	CloseConfirmation();
}

void UArenaTalentScreen::CloseConfirmation()
{
	Confirming = NAME_None;
	if (Dialog.IsValid())
	{
		Dialog->DeactivateWidget();
		Dialog.Reset();
	}
}

void UArenaTalentScreen::HandlePawnChanged(APawn* Previous, APawn* Current)
{
	if (Previous != Current)
	{
		CloseShop();
	}
}

void UArenaTalentScreen::HandleDeath(AActor* Victim)
{
	CloseShop();
}

void UArenaTalentScreen::CloseShop()
{
	UnbindSource();
	DeactivateWidget();
}

void UArenaTalentScreen::NativeOnDeactivated()
{
	UnbindSource();
	Super::NativeOnDeactivated();
}

void UArenaTalentScreen::NativeDestruct()
{
	UnbindSource();
	Super::NativeDestruct();
}

UWidget* UArenaTalentScreen::NativeGetDesiredFocusTarget() const
{
	return FocusTarget.IsValid() ? FocusTarget.Get() : ExitButton.Get();
}

FReply UArenaTalentScreen::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	// CommonUI owns the focused menu, so a second press may never reach the ability.
	if (!Event.IsRepeat() && ArenaCombatInput::GetKeys(GetOwningPlayer(), ArenaGameplayTags::InputTag_OpenLoadoutMenu).Contains(Event.GetKey()))
	{
		CloseShop();
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(Geometry, Event);
}

FReply UArenaTalentScreen::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& Event)
{
	if (ArenaCombatInput::GetKeys(GetOwningPlayer(), ArenaGameplayTags::InputTag_OpenLoadoutMenu).Contains(Event.GetEffectingButton()))
	{
		CloseShop();
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(Geometry, Event);
}

FReply UArenaTalentScreen::NativeOnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event)
{
	if (!Event.IsRepeat() && (Event.GetKey() == EKeys::Enter || Event.GetKey() == EKeys::SpaceBar))
	{
		if (ExitButton->HasAnyUserFocus() || ExitButton->HasFocusedDescendants())
		{
			CloseShop();
			return FReply::Handled();
		}
		for (const TPair<FName, TWeakObjectPtr<UArenaMenuNavButton>>& Pair : Buttons)
		{
			if (Pair.Value.IsValid() && (Pair.Value->HasAnyUserFocus() || Pair.Value->HasFocusedDescendants()))
			{
				SelectNode(Pair.Key);
				return FReply::Handled();
			}
		}
	}
	return Super::NativeOnKeyDown(Geometry, Event);
}

#undef LOCTEXT_NAMESPACE
