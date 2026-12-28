// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaLobbyWidget.h"

#include "ArenaLogChannels.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "CommonInputSubsystem.h"
#include "CommonSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameMode/ArenaLobbyGameMode.h"
#include "GameState/ArenaLobbyGameState.h"
#include "Input/CommonBoundActionBar.h"
#include "Input/CommonUIInputTypes.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Messaging/CommonGameDialog.h"
#include "Messaging/CommonMessagingSubsystem.h"
#include "Player/ArenaPlayerState.h"
#include "System/ArenaRoomChatSubsystem.h"
#include "TimerManager.h"
#include "UI/ArenaBoundActionButton.h"
#include "UI/ArenaMenuNavButton.h"
#include "UI/ArenaTabListWidgetBase.h"

#define LOCTEXT_NAMESPACE "ArenaLobbyWidget"

namespace ArenaLobbyWidget
{
	constexpr int32 TeamIdOrange = 1;
	constexpr int32 TeamIdCyan = 2;
	constexpr int32 DefaultMaxPlayers = 6;
	// Rejected ready requests have no dedicated response. Allow retry without predicting success.
	constexpr float ReadyTimeoutSeconds = 3.0f;
	constexpr int32 CrestVariantCount = 6;
	static const FName ControlsTabIdKeyboardMouse(TEXT("KeyboardMouse"));
	static const FName ControlsTabIdGamepad(TEXT("Gamepad"));

	int32 ComputeCrestVariant(const APlayerState* PlayerState)
	{
		if (!PlayerState)
		{
			return 0;
		}

		const FString Name = PlayerState->GetPlayerName();
		const uint32 Hash = !Name.IsEmpty()
			? GetTypeHash(Name)
			: static_cast<uint32>(FMath::Abs(PlayerState->GetPlayerId()));
		return static_cast<int32>(Hash % static_cast<uint32>(CrestVariantCount));
	}
}

UArenaLobbyWidget::UArenaLobbyWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputConfig = EArenaWidgetInputMode::Menu;
	bIsBackHandler = false;
	bIsBackActionDisplayedInActionBar = false;
	bSupportsActivationFocus = true;
	FrontEndMapReference = TSoftObjectPtr<UWorld>(FSoftObjectPath(TEXT("/Game/Maps/GameStartupMap.GameStartupMap")));
}

void UArenaLobbyWidget::NativePreConstruct()
{
	Super::NativePreConstruct();

	ApplyButtonMetadata();
}

void UArenaLobbyWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	SetIsFocusable(true);
	ApplyButtonMetadata();

	for (UArenaLobbySlotWidget* SeatButton : { Team1Slot0.Get(), Team1Slot1.Get(), Team1Slot2.Get(),
		Team2Slot0.Get(), Team2Slot1.Get(), Team2Slot2.Get() })
	{
		if (SeatButton)
		{
			SeatButton->OnClicked().AddUObject(this, &ThisClass::HandleSlotClicked, SeatButton);
		}
	}

	if (StartGameButton)
	{
		StartGameButton->OnClicked().AddUObject(this, &ThisClass::HandleLobbyAction);
	}

	if (ControlsBackButton)
	{
		ControlsBackButton->OnClicked().AddWeakLambda(this, [this]()
		{
			CloseControlsOverlay();
		});
	}

	if (ControlsTabList)
	{
		ControlsTabList->OnTabSelected.AddUniqueDynamic(this, &ThisClass::HandleControlsTabSelected);
	}

	RegisterLobbyActions();
}

void UArenaLobbyWidget::NativeConstruct()
{
	Super::NativeConstruct();

	EnsureControlsTabsRegistered();

	if (IsActivated() && !bListenersBound)
	{
		BindWorldListeners();
		RefreshLobbySnapshot(true);
	}
}

void UArenaLobbyWidget::NativeDestruct()
{
	UnbindWorldListeners();

	Super::NativeDestruct();
}

void UArenaLobbyWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	bControlsOverlayOpen = false;
	bControlsShowGamepad = IsUsingGamepad();

	RegisterLobbyActions();
	UpdateActionBarBindingsForOverlay();
	EnsureControlsTabsRegistered();
	SyncControlsTabSelection();

	BindWorldListeners();
	RefreshLobbySnapshot(true);
	BP_OnControlsOverlayChanged(bControlsOverlayOpen, bControlsShowGamepad);
	BP_OnInputMethodChanged(bControlsShowGamepad);
}

void UArenaLobbyWidget::NativeOnDeactivated()
{
	UnbindWorldListeners();

	Super::NativeOnDeactivated();
}

bool UArenaLobbyWidget::NativeOnHandleBackAction()
{
	HandleBackOrLeaveAction();
	return true;
}

FReply UArenaLobbyWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey PressedKey = InKeyEvent.GetKey();
	// Legacy CommonUI lets keyboard accept bubble past SCommonButton.
	// Only act on the focused control, never on a button behind the overlay.
	if (!InKeyEvent.IsRepeat() && (PressedKey == EKeys::SpaceBar || (bControlsOverlayOpen && PressedKey == EKeys::Enter)))
	{
		auto HasButtonFocus = [](const UCommonButtonBase* Button)
		{
			return Button && Button->IsInteractionEnabled() && (Button->HasAnyUserFocus() || Button->HasFocusedDescendants());
		};
		if (bControlsOverlayOpen && HasButtonFocus(ControlsBackButton))
		{
			CloseControlsOverlay();
			return FReply::Handled();
		}
		if (!bControlsOverlayOpen && HasButtonFocus(StartGameButton))
		{
			HandleLobbyAction();
			return FReply::Handled();
		}
		if (HasButtonFocus(Cast<UCommonButtonBase>(FindSafeBottomBarFocusTarget())))
		{
			ToggleControlsOverlay();
			return FReply::Handled();
		}
	}

	// Only fall back to direct key handling when CommonUI action routing is unavailable (e.g. headless tests without a router).
	if (!ControlsActionHandle.IsValid())
	{
		if (PressedKey == EKeys::F1)
		{
			ToggleControlsOverlay();
			return FReply::Handled();
		}

		if (PressedKey == EKeys::Escape)
		{
			HandleBackOrLeaveAction();
			return FReply::Handled();
		}
	}

	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

UWidget* UArenaLobbyWidget::NativeGetDesiredFocusTarget() const
{
	if (bControlsOverlayOpen && ControlsBackButton)
	{
		return ControlsBackButton;
	}

	if (LobbySnapshot.bCanUseLobbyAction && StartGameButton && StartGameButton->IsInteractionEnabled())
	{
		return StartGameButton;
	}

	if (UWidget* SafeActionTarget = FindSafeBottomBarFocusTarget())
	{
		return SafeActionTarget;
	}

	// CommonUI builds the bound action bar on a deferred tick. Keep focus inside
	// the lobby until the Controls button exists.
	return const_cast<ThisClass*>(this);
}

void UArenaLobbyWidget::HandleLobbyAction()
{
	if (!IsActivated() || bControlsOverlayOpen || !LobbySnapshot.bCanUseLobbyAction
		|| !StartGameButton || !StartGameButton->IsInteractionEnabled())
	{
		return;
	}

	if (LobbySnapshot.bLocalPlayerIsHost)
	{
		RequestStartGame();
	}
	else if (AArenaPlayerState* Player = GetOwningPlayerState<AArenaPlayerState>())
	{
		const AArenaLobbyGameState* Lobby = ObservedLobbyGameState.Get();
		if (!Lobby || !Lobby->HasLobbySlot(Player) || !IsValid(Lobby->GetHostPlayerState())
			|| Player == Lobby->GetHostPlayerState() || Lobby->IsLobbyClosed() || Lobby->IsCountingDown()
			|| Lobby->IsPlayerReady(Player) != LobbySnapshot.bLocalPlayerReady)
		{
			RefreshLobbySnapshot(false);
			return;
		}

		const bool bReady = !LobbySnapshot.bLocalPlayerReady;
		ReadyRequester = Player;
		ReadyRequestGeneration = Lobby->GetCountdownGeneration();
		GetWorld()->GetTimerManager().SetTimer(ReadyTimeoutHandle, this, &ThisClass::HandleReadyTimeout,
			ArenaLobbyWidget::ReadyTimeoutSeconds, false);
		LobbySnapshot.bCanUseLobbyAction = false;
		UpdateSlotInteraction();
		StartGameButton->SetBusy(true, FText::GetEmpty());
		StartGameButton->BP_OnActionStateChanged();
		BP_OnReadyRequested(bReady);
		Player->RequestLobbyReady(bReady);
	}
}

void UArenaLobbyWidget::ClearReadyRequest()
{
	ReadyRequester.Reset();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(ReadyTimeoutHandle);
	}
}

void UArenaLobbyWidget::HandleReadyTimeout()
{
	ReadyRequester.Reset();
	RefreshLobbySnapshot(false);
}

void UArenaLobbyWidget::RequestStartGame()
{
	if (!IsActivated() || bControlsOverlayOpen || LobbySnapshot.bIsStartingMatch || !IsLocalPlayerAuthoritativeHost())
	{
		return;
	}

	if (AArenaLobbyGameMode* LobbyGameMode = GetWorld()->GetAuthGameMode<AArenaLobbyGameMode>())
	{
		LobbyGameMode->TryStartGame(GetOwningPlayer());
	}
}

void UArenaLobbyWidget::UpdateLobbyAction(const FArenaLobbySnapshot& Previous, bool bIsInitialSnapshot)
{
	if (!StartGameButton)
	{
		return;
	}

	const bool bRoleChanged = Previous.bLocalPlayerIsHost != LobbySnapshot.bLocalPlayerIsHost;
	const bool bReadyChanged = Previous.bLocalPlayerReady != LobbySnapshot.bLocalPlayerReady;
	const bool bLockChanged = Previous.bIsStartingMatch != LobbySnapshot.bIsStartingMatch;
	const APlayerState* LocalPlayerState = GetOwningPlayerState();
	const FArenaLobbySlotSnapshot* OldSeat = Previous.FindSeat(LocalPlayerState);
	const FArenaLobbySlotSnapshot* NewSeat = LobbySnapshot.FindSeat(LocalPlayerState);
	const bool bWasGuest = OldSeat && OldSeat->bIsLocalPlayer && OldSeat->bIsGuest;
	const bool bIsGuest = NewSeat && NewSeat->bIsLocalPlayer && NewSeat->bIsGuest;
	const bool bPending = ReadyRequester.IsValid();
	const bool bRestoreFocus = !bPending && !LobbySnapshot.bCanUseLobbyAction && !bControlsOverlayOpen
		&& (StartGameButton->HasAnyUserFocus() || StartGameButton->HasFocusedDescendants());
	if (bIsInitialSnapshot || bRoleChanged || bReadyChanged)
	{
		const FText Label = LobbySnapshot.bLocalPlayerIsHost
			? LOCTEXT("StartGameLabel", "START GAME")
			: (LobbySnapshot.bLocalPlayerReady ? LOCTEXT("CancelReadyLabel", "CANCEL READY") : LOCTEXT("ReadyLabel", "READY"));
		StartGameButton->SetButtonText(Label);
	}

	const bool bBusy = bPending || LobbySnapshot.bIsStartingMatch;
	if (StartGameButton->GetIsBusy() != bBusy || bLockChanged)
	{
		StartGameButton->SetBusy(bBusy,
			LobbySnapshot.bIsStartingMatch ? LOCTEXT("StartingMatch", "STARTING...") : FText::GetEmpty());
	}

	// Keep CommonUI in charge of dimming the button. Disabling the whole widget also dims its children.
	StartGameButton->SetIsInteractionEnabled(LobbySnapshot.bCanUseLobbyAction);
	StartGameButton->SetIsFocusable(bPending || LobbySnapshot.bCanUseLobbyAction);
	if (!bIsInitialSnapshot && !bRoleChanged && bLockChanged && LobbySnapshot.bLocalPlayerIsHost)
	{
		StartGameButton->BP_OnActionStateChanged();
	}
	if (bIsInitialSnapshot || bReadyChanged || bWasGuest != bIsGuest)
	{
		BP_OnLocalReadinessUpdated(bIsGuest && NewSeat->bIsReady, bIsInitialSnapshot || !bWasGuest || !bIsGuest);
	}
	if (bRestoreFocus)
	{
		RestoreMainLobbyFocus();
	}
}

void UArenaLobbyWidget::HandleSlotClicked(UArenaLobbySlotWidget* SeatButton)
{
	if (!IsActivated() || bControlsOverlayOpen || LobbySnapshot.bIsStartingMatch
		|| ReadyRequester.IsValid() || !SeatButton || !SeatButton->IsInteractionEnabled())
	{
		return;
	}
	const FArenaLobbySlotSnapshot& Target = SeatButton->GetSlotSnapshot();
	AArenaPlayerState* Player = GetOwningPlayerState<AArenaPlayerState>();
	const AArenaLobbyGameState* Lobby = ObservedLobbyGameState.Get();
	if (Player && Lobby && !Lobby->IsLobbyClosed() && !Lobby->IsCountingDown() && Lobby->HasLobbySlot(Player)
		&& !Target.bIsOccupied && !Lobby->GetSlotOccupant(Target.TeamId, Target.SlotIndex))
	{
		ClearSlotRequest();
		if (Lobby->IsPlayerReady(Player))
		{
			ConflictedSeat = SeatButton;
			BP_OnSlotConflict(SeatButton, Target.TeamId, LOCTEXT("ReadySeatLockedBody", "Select CANCEL READY to change seats."));
			return;
		}
		SlotRequester = Player;
		Player->RequestLobbySlot(Target.TeamId, Target.SlotIndex, FSimpleDelegate::CreateUObject(
			this, &ThisClass::HandleSlotTaken, TWeakObjectPtr<UArenaLobbySlotWidget>(SeatButton)));
	}
}

void UArenaLobbyWidget::HandleSlotTaken(TWeakObjectPtr<UArenaLobbySlotWidget> RequestedSeat)
{
	UArenaLobbySlotWidget* Seat = RequestedSeat.Get();
	if (!Seat || !IsActivated() || bControlsOverlayOpen || LobbySnapshot.bIsStartingMatch || !SlotRequester.IsValid()
		|| SlotRequester.Get() != GetOwningPlayerState() || Seat->GetSlotSnapshot().bIsLocalPlayer)
	{
		return;
	}

	// The owner's RPC can arrive before the seating chart on GameState.
	ConflictedSeat = Seat;
	BP_OnSlotConflict(Seat, Seat->GetSlotSnapshot().TeamId, LOCTEXT("SlotAlreadyTaken", "SLOT ALREADY TAKEN"));
}

void UArenaLobbyWidget::ClearSlotRequest()
{
	if (AArenaPlayerState* Player = SlotRequester.Get())
	{
		Player->ClearLobbySlotCallback(this);
	}
	SlotRequester.Reset();
	if (ConflictedSeat.IsValid())
	{
		ConflictedSeat.Reset();
		BP_OnSlotConflict(nullptr, INDEX_NONE, FText::GetEmpty());
	}
}

void UArenaLobbyWidget::UpdateSlotInteraction()
{
	const AArenaLobbyGameState* Lobby = ObservedLobbyGameState.Get();
	// Keep confirmed guests' empty rows clickable for the explanation. Don't race a pending ready RPC.
	const bool bAllowClicks = IsActivated() && !bControlsOverlayOpen && !LobbySnapshot.bIsStartingMatch && !ReadyRequester.IsValid()
		&& Lobby && !Lobby->IsLobbyClosed() && Lobby->HasLobbySlot(GetOwningPlayerState());
	bool bRestoreFocus = false;
	for (UArenaLobbySlotWidget* SeatButton : { Team1Slot0.Get(), Team1Slot1.Get(), Team1Slot2.Get(),
		Team2Slot0.Get(), Team2Slot1.Get(), Team2Slot2.Get() })
	{
		if (SeatButton)
		{
			const FArenaLobbySlotSnapshot& Seat = SeatButton->GetSlotSnapshot();
			const bool bAvailable = bAllowClicks && Seat.SlotIndex < LobbySnapshot.PlayersPerTeam && !Seat.bIsOccupied;
			bRestoreFocus |= !bAvailable && (SeatButton->HasAnyUserFocus() || SeatButton->HasFocusedDescendants());
			SeatButton->SetMoveEnabled(bAvailable);
		}
	}
	if (bRestoreFocus && !bControlsOverlayOpen)
	{
		RestoreMainLobbyFocus();
	}
}

bool UArenaLobbyWidget::IsTravelingToMatch() const
{
	const UWorld* World = GetWorld();
	const AArenaLobbyGameMode* Mode = World ? World->GetAuthGameMode<AArenaLobbyGameMode>() : nullptr;
	return World && (World->IsInSeamlessTravel() || (Mode && Mode->IsStartGameRequested()));
}

void UArenaLobbyWidget::RequestLeaveLobby()
{
	if (IsTravelingToMatch())
	{
		return;
	}

	ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	UCommonMessagingSubsystem* Messaging = LocalPlayer ? LocalPlayer->GetSubsystem<UCommonMessagingSubsystem>() : nullptr;
	if (!Messaging)
	{
		UE_LOG(LogArena, Warning, TEXT("RequestLeaveLobby on %s found no messaging subsystem."), *GetNameSafe(this));
		return;
	}

	const FText DialogBody = LobbySnapshot.bLocalPlayerIsHost
		? LOCTEXT("LeaveLobbyHostBody", "Leaving will close this lobby for all players.")
		: LOCTEXT("LeaveLobbyGuestBody", "You will return to the main menu.");

	UCommonGameDialogDescriptor* Descriptor = UCommonGameDialogDescriptor::CreateConfirmationYesNo(
		LOCTEXT("LeaveLobbyTitle", "LEAVE LOBBY?"),
		DialogBody);

	Messaging->ShowConfirmation(Descriptor, FCommonMessagingResultDelegate::CreateWeakLambda(this, [this](ECommonMessagingResult Result)
	{
		if (IsTravelingToMatch())
		{
			return;
		}
		if (Result == ECommonMessagingResult::Confirmed)
		{
			if (IsLocalPlayerAuthoritativeHost())
			{
				UWorld* World = GetWorld();
				AArenaLobbyGameMode* LobbyGameMode = World ? World->GetAuthGameMode<AArenaLobbyGameMode>() : nullptr;
				if (LobbyGameMode && LobbyGameMode->TryCloseLobbyByHost(GetOwningPlayer(), FrontEndMapReference))
				{
					return;
				}
			}

			if (const UGameInstance* GameInstance = GetGameInstance())
			{
				if (UCommonSessionSubsystem* SessionSubsystem = GameInstance->GetSubsystem<UCommonSessionSubsystem>())
				{
					SessionSubsystem->MarkWorldVoluntarilyLeaving(GetWorld());
				}
			}

			CleanUpActiveSessions();
			if (!FrontEndMapReference.IsNull())
			{
				UGameplayStatics::OpenLevelBySoftObjectPtr(this, FrontEndMapReference, true);
			}
			else
			{
				UE_LOG(LogArena, Warning, TEXT("RequestLeaveLobby on %s has unset FrontEndMapReference."), *GetNameSafe(this));
			}
		}
		else
		{
			RestoreMainLobbyFocus();
		}
	}));
}

void UArenaLobbyWidget::ToggleControlsOverlay()
{
	if (bControlsOverlayOpen)
	{
		CloseControlsOverlay();
	}
	else
	{
		OpenControlsOverlay();
	}
}

void UArenaLobbyWidget::OpenControlsOverlay()
{
	if (bControlsOverlayOpen)
	{
		return;
	}

	bControlsOverlayOpen = true;
	ClearSlotRequest();
	bControlsShowGamepad = IsUsingGamepad();
	LobbySnapshot.bControlsOverlayOpen = true;
	UpdateSlotInteraction();
	LobbySnapshot.bControlsShowGamepad = bControlsShowGamepad;

	UpdateActionBarBindingsForOverlay();
	EnsureControlsTabsRegistered();
	SyncControlsTabSelection();

	BP_OnControlsOverlayChanged(true, bControlsShowGamepad);
	if (ControlsBackButton)
	{
		ControlsBackButton->SetFocus();
	}
}

void UArenaLobbyWidget::CloseControlsOverlay()
{
	if (!bControlsOverlayOpen)
	{
		return;
	}

	bControlsOverlayOpen = false;
	LobbySnapshot.bControlsOverlayOpen = false;
	UpdateSlotInteraction();

	UpdateActionBarBindingsForOverlay();

	BP_OnControlsOverlayChanged(false, bControlsShowGamepad);
	RestoreMainLobbyFocus();
}

void UArenaLobbyWidget::SetControlsTabGamepad(bool bInShowGamepad)
{
	if (bControlsShowGamepad == bInShowGamepad)
	{
		SyncControlsTabSelection();
		return;
	}

	bControlsShowGamepad = bInShowGamepad;
	LobbySnapshot.bControlsShowGamepad = bControlsShowGamepad;
	SyncControlsTabSelection();
	BP_OnControlsOverlayChanged(bControlsOverlayOpen, bControlsShowGamepad);
}

void UArenaLobbyWidget::RefreshLobbySnapshot(bool bIsInitialSnapshot)
{
	SyncTeamObservers();
	const FArenaLobbySnapshot Previous = MoveTemp(LobbySnapshot);
	LobbySnapshot = BuildLobbySnapshot();

	if (ReadyTimeoutHandle.IsValid())
	{
		const AArenaLobbyGameState* Lobby = ObservedLobbyGameState.Get();
		if (!Lobby || !LobbySnapshot.bCanUseLobbyAction || LobbySnapshot.bLocalPlayerIsHost
			|| ReadyRequester.Get() != GetOwningPlayerState() || ReadyRequestGeneration != Lobby->GetCountdownGeneration()
			|| Previous.bLocalPlayerReady != LobbySnapshot.bLocalPlayerReady)
		{
			ClearReadyRequest();
		}
		else
		{
			LobbySnapshot.bCanUseLobbyAction = false;
		}
	}

	if ((LobbySnapshot.bIsStartingMatch && !Previous.bIsStartingMatch)
		|| LobbySnapshot.bLocalPlayerReady != Previous.bLocalPlayerReady)
	{
		ClearSlotRequest();
	}
	if (bListenersBound && (bIsInitialSnapshot || Previous.bIsCountingDown != LobbySnapshot.bIsCountingDown))
	{
		FTimerManager& Timers = GetWorld()->GetTimerManager();
		if (LobbySnapshot.bIsCountingDown)
		{
			Timers.SetTimer(CountdownRefreshHandle, this, &ThisClass::RefreshCountdown, 0.05f, true);
		}
		else
		{
			Timers.ClearTimer(CountdownRefreshHandle);
		}
	}
	PushSlotsToWidgets(Previous, bIsInitialSnapshot);
	BP_OnLobbySnapshotUpdated(LobbySnapshot, bIsInitialSnapshot);
	UpdateLobbyAction(Previous, bIsInitialSnapshot);
	UpdateSlotInteraction();
}

bool UArenaLobbyWidget::IsUsingGamepad() const
{
	const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	const UCommonInputSubsystem* InputSubsystem = LocalPlayer ? UCommonInputSubsystem::Get(LocalPlayer) : nullptr;
	return InputSubsystem && InputSubsystem->GetCurrentInputType() == ECommonInputType::Gamepad;
}

UCommonBoundActionBar* UArenaLobbyWidget::ResolveCommonBoundActionBar() const
{
	if (!BottomActionBar || !BottomActionBar->WidgetTree)
	{
		return nullptr;
	}

	UCommonBoundActionBar* FoundBar = nullptr;
	BottomActionBar->WidgetTree->ForEachWidget([&FoundBar](UWidget* ChildWidget)
	{
		if (!FoundBar)
		{
			FoundBar = Cast<UCommonBoundActionBar>(ChildWidget);
		}
	});

	return FoundBar;
}

void UArenaLobbyWidget::ApplyButtonMetadata()
{
	if (ControlsBackButton)
	{
		ControlsBackButton->SetNavMetadata(FText::GetEmpty(), LOCTEXT("BackLabel", "BACK"), FText::GetEmpty(), false);
	}
}

void UArenaLobbyWidget::RegisterLobbyActions()
{
	if (bActionsRegistered)
	{
		return;
	}

	if (!ControlsActionData.IsNull())
	{
		ControlsActionHandle = RegisterUIActionBinding(FBindUIActionArgs(
			ControlsActionData,
			/*bDisplayInActionBar=*/true,
			FSimpleDelegate::CreateUObject(this, &ThisClass::ToggleControlsOverlay)));
	}

	if (!LeaveLobbyActionData.IsNull())
	{
		LeaveLobbyActionHandle = RegisterUIActionBinding(FBindUIActionArgs(
			LeaveLobbyActionData,
			/*bDisplayInActionBar=*/true,
			FSimpleDelegate::CreateUObject(this, &ThisClass::HandleBackOrLeaveAction)));
	}

	if (!CloseControlsActionData.IsNull())
	{
		CloseControlsActionHandle = RegisterUIActionBinding(FBindUIActionArgs(
			CloseControlsActionData,
			/*bDisplayInActionBar=*/true,
			FSimpleDelegate::CreateUObject(this, &ThisClass::CloseControlsOverlay)));

		if (CloseControlsActionHandle.IsValid())
		{
			RemoveActionBinding(CloseControlsActionHandle);
		}
	}

	bActionsRegistered = ControlsActionHandle.IsValid() || LeaveLobbyActionHandle.IsValid() || CloseControlsActionHandle.IsValid();
}

void UArenaLobbyWidget::HandleChatAction()
{
	if (UArenaRoomChatSubsystem* Chat = ULocalPlayer::GetSubsystem<UArenaRoomChatSubsystem>(GetOwningLocalPlayer()))
	{
		Chat->OpenFromShortcut();
	}
}

void UArenaLobbyWidget::UpdateChatAction()
{
	const UArenaRoomChatSubsystem* Chat = ULocalPlayer::GetSubsystem<UArenaRoomChatSubsystem>(GetOwningLocalPlayer());
	const bool bShouldBind = IsActivated() && !bControlsOverlayOpen && !ChatActionData.IsNull() && Chat && Chat->HasChatShortcut();
	if (bShouldBind && !ChatActionHandle.IsValid())
	{
		ChatActionHandle = RegisterUIActionBinding(FBindUIActionArgs(
			ChatActionData,
			/*bDisplayInActionBar=*/true,
			FSimpleDelegate::CreateUObject(this, &ThisClass::HandleChatAction)));
	}
	else if (bShouldBind && !GetActionBindings().Contains(ChatActionHandle))
	{
		AddActionBinding(ChatActionHandle);
	}
	else if (!bShouldBind && ChatActionHandle.IsValid() && GetActionBindings().Contains(ChatActionHandle))
	{
		RemoveActionBinding(ChatActionHandle);
	}
}

void UArenaLobbyWidget::UpdateActionBarBindingsForOverlay()
{
	UpdateChatAction();
	if (!bActionsRegistered)
	{
		return;
	}

	if (bControlsOverlayOpen)
	{
		if (LeaveLobbyActionHandle.IsValid() && GetActionBindings().Contains(LeaveLobbyActionHandle))
		{
			RemoveActionBinding(LeaveLobbyActionHandle);
		}
		if (CloseControlsActionHandle.IsValid() && !GetActionBindings().Contains(CloseControlsActionHandle))
		{
			AddActionBinding(CloseControlsActionHandle);
		}
	}
	else
	{
		if (CloseControlsActionHandle.IsValid() && GetActionBindings().Contains(CloseControlsActionHandle))
		{
			RemoveActionBinding(CloseControlsActionHandle);
		}
		if (LeaveLobbyActionHandle.IsValid() && !GetActionBindings().Contains(LeaveLobbyActionHandle))
		{
			AddActionBinding(LeaveLobbyActionHandle);
		}
	}
}

void UArenaLobbyWidget::EnsureControlsTabsRegistered()
{
	if (!ControlsTabList || !ControlsTabButtonClass)
	{
		return;
	}

	ControlsTabList->OnTabSelected.AddUniqueDynamic(this, &ThisClass::HandleControlsTabSelected);

	if (ControlsTabList->GetTabButtonBaseByID(ArenaLobbyWidget::ControlsTabIdKeyboardMouse) == nullptr)
	{
		FArenaTabDescriptor KbmDesc;
		KbmDesc.TabId = ArenaLobbyWidget::ControlsTabIdKeyboardMouse;
		KbmDesc.TabText = LOCTEXT("ControlsKeyboardTab", "KEYBOARD & MOUSE");
		KbmDesc.TabButtonType = ControlsTabButtonClass;
		ControlsTabList->RegisterDynamicTab(KbmDesc);
	}

	if (ControlsTabList->GetTabButtonBaseByID(ArenaLobbyWidget::ControlsTabIdGamepad) == nullptr)
	{
		FArenaTabDescriptor GamepadDesc;
		GamepadDesc.TabId = ArenaLobbyWidget::ControlsTabIdGamepad;
		GamepadDesc.TabText = LOCTEXT("ControlsGamepadTab", "GAMEPAD");
		GamepadDesc.TabButtonType = ControlsTabButtonClass;
		ControlsTabList->RegisterDynamicTab(GamepadDesc);
	}
}

void UArenaLobbyWidget::SyncControlsTabSelection()
{
	if (!ControlsTabList || bSyncingControlsTab)
	{
		return;
	}

	const FName TargetTabId = bControlsShowGamepad
		? ArenaLobbyWidget::ControlsTabIdGamepad
		: ArenaLobbyWidget::ControlsTabIdKeyboardMouse;

	if (ControlsTabList->GetSelectedTabId() == TargetTabId)
	{
		return;
	}

	bSyncingControlsTab = true;
	ControlsTabList->SelectTabByID(TargetTabId, /*bSuppressClickFeedback=*/true);
	bSyncingControlsTab = false;
}

void UArenaLobbyWidget::HandleControlsTabSelected(FName TabId)
{
	if (bSyncingControlsTab)
	{
		return;
	}

	const bool bSelectedGamepad = (TabId == ArenaLobbyWidget::ControlsTabIdGamepad);
	if (bControlsShowGamepad != bSelectedGamepad)
	{
		bControlsShowGamepad = bSelectedGamepad;
		LobbySnapshot.bControlsShowGamepad = bControlsShowGamepad;
		BP_OnControlsOverlayChanged(bControlsOverlayOpen, bControlsShowGamepad);
	}
}

void UArenaLobbyWidget::HandleBackOrLeaveAction()
{
	if (bControlsOverlayOpen)
	{
		CloseControlsOverlay();
		return;
	}

	RequestLeaveLobby();
}

void UArenaLobbyWidget::BindWorldListeners()
{
	if (bListenersBound)
	{
		return;
	}

	if (UWorld* World = GetWorld())
	{
		if (AArenaLobbyGameState* LobbyGS = World->GetGameState<AArenaLobbyGameState>())
		{
			ObservedLobbyGameState = LobbyGS;
			LobbyStateChangedHandle = LobbyGS->OnLobbyStateChanged.AddUObject(this, &ThisClass::HandleLobbyStateChanged);
		}

		World->GetTimerManager().SetTimer(
			RefreshTimerHandle,
			this,
			&ThisClass::HandleRefreshTimer,
			FMath::Max(0.1f, RefreshIntervalSeconds),
			true);
	}

	if (const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer())
	{
		if (UCommonInputSubsystem* InputSubsystem = UCommonInputSubsystem::Get(LocalPlayer))
		{
			InputMethodChangedHandle = InputSubsystem->OnInputMethodChangedNative.AddUObject(this, &ThisClass::HandleInputMethodChanged);
		}
		if (UArenaRoomChatSubsystem* Chat = LocalPlayer->GetSubsystem<UArenaRoomChatSubsystem>())
		{
			Chat->OnShortcutChanged.AddUObject(this, &ThisClass::UpdateChatAction);
			UpdateChatAction();
		}
	}

	bListenersBound = true;
}

void UArenaLobbyWidget::UnbindWorldListeners()
{
	ClearReadyRequest();
	ClearSlotRequest();
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(RefreshTimerHandle);
		World->GetTimerManager().ClearTimer(CountdownRefreshHandle);
	}
	RefreshTimerHandle.Invalidate();

	if (AArenaLobbyGameState* LobbyGS = ObservedLobbyGameState.Get())
	{
		LobbyGS->OnLobbyStateChanged.Remove(LobbyStateChangedHandle);
	}
	ObservedLobbyGameState.Reset();
	LobbyStateChangedHandle.Reset();

	if (const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer())
	{
		if (UCommonInputSubsystem* InputSubsystem = UCommonInputSubsystem::Get(LocalPlayer))
		{
			InputSubsystem->OnInputMethodChangedNative.Remove(InputMethodChangedHandle);
		}
		if (UArenaRoomChatSubsystem* Chat = LocalPlayer->GetSubsystem<UArenaRoomChatSubsystem>())
		{
			Chat->OnShortcutChanged.RemoveAll(this);
		}
	}
	InputMethodChangedHandle.Reset();

	UnbindAllTeamObservers();
	bListenersBound = false;
}

void UArenaLobbyWidget::SyncTeamObservers()
{
	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;

	// If the LobbyGameState arrived late on a client, bind its event now.
	if (!ObservedLobbyGameState.IsValid() && World)
	{
		if (AArenaLobbyGameState* LobbyGS = World->GetGameState<AArenaLobbyGameState>())
		{
			ObservedLobbyGameState = LobbyGS;
			LobbyStateChangedHandle = LobbyGS->OnLobbyStateChanged.AddUObject(this, &ThisClass::HandleLobbyStateChanged);
		}
	}

	TSet<AArenaPlayerState*> CurrentPlayers;
	if (GameState)
	{
		for (APlayerState* PS : GameState->PlayerArray)
		{
			if (AArenaPlayerState* ArenaPS = Cast<AArenaPlayerState>(PS))
			{
				CurrentPlayers.Add(ArenaPS);
			}
		}
	}

	for (int32 Index = ObservedPlayerStates.Num() - 1; Index >= 0; --Index)
	{
		AArenaPlayerState* TrackedPS = ObservedPlayerStates[Index].Get();
		if (!TrackedPS || !CurrentPlayers.Contains(TrackedPS))
		{
			if (TrackedPS)
			{
				if (FOnArenaTeamIndexChangedDelegate* Delegate = TrackedPS->GetOnTeamIndexChangedDelegate())
				{
					Delegate->RemoveDynamic(this, &ThisClass::HandleObservedTeamChanged);
				}
			}
			ObservedPlayerStates.RemoveAtSwap(Index);
		}
	}

	for (AArenaPlayerState* ArenaPS : CurrentPlayers)
	{
		const bool bAlreadyTracked = ObservedPlayerStates.ContainsByPredicate([ArenaPS](const TWeakObjectPtr<AArenaPlayerState>& Entry)
		{
			return Entry.Get() == ArenaPS;
		});

		if (!bAlreadyTracked)
		{
			if (FOnArenaTeamIndexChangedDelegate* Delegate = ArenaPS->GetOnTeamIndexChangedDelegate())
			{
				Delegate->AddUniqueDynamic(this, &ThisClass::HandleObservedTeamChanged);
			}
			ObservedPlayerStates.Add(ArenaPS);
		}
	}
}

void UArenaLobbyWidget::UnbindAllTeamObservers()
{
	for (const TWeakObjectPtr<AArenaPlayerState>& Entry : ObservedPlayerStates)
	{
		if (AArenaPlayerState* TrackedPS = Entry.Get())
		{
			if (FOnArenaTeamIndexChangedDelegate* Delegate = TrackedPS->GetOnTeamIndexChangedDelegate())
			{
				Delegate->RemoveDynamic(this, &ThisClass::HandleObservedTeamChanged);
			}
		}
	}
	ObservedPlayerStates.Reset();
}

void UArenaLobbyWidget::HandleLobbyStateChanged()
{
	RefreshLobbySnapshot(false);
}

void UArenaLobbyWidget::RefreshCountdown()
{
	const AArenaLobbyGameState* Lobby = ObservedLobbyGameState.Get();
	if (Lobby && Lobby->IsCountingDown())
	{
		const int32 Seconds = Lobby->GetCountdownSecondsRemaining();
		if (Seconds != LobbySnapshot.CountdownSeconds)
		{
			LobbySnapshot.CountdownSeconds = Seconds;
			LobbySnapshot.CountdownText = FText::AsNumber(Seconds);
			BP_OnLobbySnapshotUpdated(LobbySnapshot, false);
		}
	}
}

void UArenaLobbyWidget::HandleRefreshTimer()
{
	RefreshLobbySnapshot(false);
	if (IsActivated() && HasAnyUserFocus() && !bControlsOverlayOpen)
	{
		if (UWidget* Target = NativeGetDesiredFocusTarget(); Target && Target != this)
		{
			Target->SetFocus();
		}
	}
}

void UArenaLobbyWidget::HandleInputMethodChanged(ECommonInputType CurrentInputType)
{
	const bool bNowGamepad = (CurrentInputType == ECommonInputType::Gamepad);
	bControlsShowGamepad = bNowGamepad;
	LobbySnapshot.bControlsShowGamepad = bNowGamepad;

	SyncControlsTabSelection();
	BP_OnInputMethodChanged(bNowGamepad);

	if (bControlsOverlayOpen)
	{
		BP_OnControlsOverlayChanged(true, bControlsShowGamepad);
	}
}

void UArenaLobbyWidget::HandleObservedTeamChanged(UObject* TeamAgent, int32 OldTeamId, int32 NewTeamId)
{
	RefreshLobbySnapshot(false);
}

bool UArenaLobbyWidget::IsLocalPlayerAuthoritativeHost() const
{
	const APlayerController* OwningPC = GetOwningPlayer();
	if (!OwningPC || !OwningPC->HasAuthority() || !OwningPC->IsLocalController())
	{
		return false;
	}

	const UWorld* World = GetWorld();
	const AArenaLobbyGameState* LobbyGS = World ? World->GetGameState<AArenaLobbyGameState>() : nullptr;
	const APlayerState* AuthoritativeHostPS = LobbyGS ? LobbyGS->GetHostPlayerState() : nullptr;
	return IsValid(AuthoritativeHostPS) && OwningPC->PlayerState == AuthoritativeHostPS;
}

UWidget* UArenaLobbyWidget::FindSafeBottomBarFocusTarget() const
{
	const UCommonBoundActionBar* ActionBar = ResolveCommonBoundActionBar();
	if (!ActionBar)
	{
		return nullptr;
	}

	for (UUserWidget* Entry : ActionBar->GetAllEntries())
	{
		if (UArenaBoundActionButton* ArenaActionButton = Cast<UArenaBoundActionButton>(Entry))
		{
			if (ArenaActionButton->GetIsFocusable() && !ArenaActionButton->GetIsDestructive() && ArenaActionButton->IsInteractionEnabled())
			{
				return ArenaActionButton;
			}
		}
	}

	return nullptr;
}

FArenaLobbySnapshot UArenaLobbyWidget::BuildLobbySnapshot() const
{
	FArenaLobbySnapshot Snapshot;
	Snapshot.bControlsOverlayOpen = bControlsOverlayOpen;
	Snapshot.bControlsShowGamepad = bControlsShowGamepad;

	const UWorld* World = GetWorld();
	const AGameStateBase* GameState = World ? World->GetGameState() : nullptr;
	const AArenaLobbyGameState* LobbyGS = Cast<AArenaLobbyGameState>(GameState);
	const APlayerController* LocalPC = GetOwningPlayer();
	const APlayerState* LocalPS = LocalPC ? LocalPC->PlayerState : nullptr;

	Snapshot.MaxPlayers = LobbyGS ? FMath::Max(2, LobbyGS->GetMaxPlayerCount()) : ArenaLobbyWidget::DefaultMaxPlayers;
	Snapshot.PlayersPerTeam = FMath::Max(1, Snapshot.MaxPlayers / 2);

	const APlayerState* AuthoritativeHostPS = LobbyGS ? LobbyGS->GetHostPlayerState() : nullptr;
	Snapshot.bLocalPlayerIsHost = IsLocalPlayerAuthoritativeHost();
	Snapshot.bIsCountingDown = LobbyGS && LobbyGS->IsCountingDown();
	Snapshot.bIsStartingMatch = Snapshot.bIsCountingDown || IsTravelingToMatch();
	if (Snapshot.bIsCountingDown)
	{
		Snapshot.CountdownSeconds = LobbyGS->GetCountdownSecondsRemaining();
		Snapshot.CountdownText = FText::AsNumber(Snapshot.CountdownSeconds);
	}
	const bool bEveryoneReady = LobbyGS && LobbyGS->AreAllPlayersReady();
	Snapshot.bLocalPlayerReady = LobbyGS && LobbyGS->IsPlayerReady(LocalPS);
	Snapshot.bCanUseLobbyAction = LobbyGS && !LobbyGS->IsLobbyClosed() && !Snapshot.bIsStartingMatch
		&& IsValid(AuthoritativeHostPS) && IsValid(LocalPS) && LobbyGS->HasLobbySlot(LocalPS)
		&& (Snapshot.bLocalPlayerIsHost ? bEveryoneReady : LocalPS != AuthoritativeHostPS);

	auto IsPlayerHost = [AuthoritativeHostPS](const APlayerState* PS) -> bool
	{
		return PS && PS == AuthoritativeHostPS;
	};

	auto MakeOccupiedSlot = [this, LocalPS, LobbyGS, AuthoritativeHostPS, &IsPlayerHost](APlayerState* PS, int32 TeamId, int32 SlotIndex) -> FArenaLobbySlotSnapshot
	{
		FArenaLobbySlotSnapshot Slot;
		Slot.bIsOccupied = true;
		Slot.TeamId = TeamId;
		Slot.SlotIndex = SlotIndex;
		Slot.PlayerState = PS;
		Slot.bIsHost = IsPlayerHost(PS);
		Slot.bIsGuest = TeamId != INDEX_NONE && IsValid(AuthoritativeHostPS) && !Slot.bIsHost;
		Slot.bIsReady = Slot.bIsGuest && LobbyGS->IsPlayerReady(PS);
		Slot.bIsLocalPlayer = (PS == LocalPS);
		Slot.CrestVariantIndex = ArenaLobbyWidget::ComputeCrestVariant(PS);

		const FString RawName = PS->GetPlayerName();
		Slot.PlayerName = RawName.IsEmpty()
			? LOCTEXT("UnknownPlayer", "OPERATOR")
			: FText::FromString(RawName);

		const float RawPing = PS->GetPingInMilliseconds();
		if (RawPing >= 0.0f)
		{
			Slot.PingMs = FMath::RoundToInt(RawPing);
			Slot.bIsHighLatency = (Slot.PingMs >= HighLatencyThresholdMs);
		}
		else
		{
			Slot.PingMs = -1;
			Slot.bIsHighLatency = false;
		}

		return Slot;
	};

	auto MakeEmptySlot = [&Snapshot](int32 TeamId, int32 SlotIndex) -> FArenaLobbySlotSnapshot
	{
		FArenaLobbySlotSnapshot Slot;
		Slot.bIsOccupied = false;
		Slot.bIsReadyLocked = Snapshot.bLocalPlayerReady;
		Slot.TeamId = TeamId;
		Slot.SlotIndex = SlotIndex;
		Slot.PingMs = -1;
		return Slot;
	};

	// Use the replicated seat map for both team and row. PlayerState team updates
	// may arrive separately, and must never cause another player to slide into a vacancy.
	TSet<const APlayerState*> SeatedPlayers;
	auto FillTeam = [&](int32 TeamId, TArray<FArenaLobbySlotSnapshot>& Slots, int32& Count)
	{
		for (int32 Index = 0; Index < AArenaLobbyGameState::SlotsPerTeam; ++Index)
		{
			APlayerState* Player = LobbyGS ? LobbyGS->GetSlotOccupant(TeamId, Index) : nullptr;
			if (IsValid(Player) && !Player->IsInactive() && !Player->IsOnlyASpectator() && LobbyGS->PlayerArray.Contains(Player))
			{
				Slots.Add(MakeOccupiedSlot(Player, TeamId, Index));
				SeatedPlayers.Add(Player);
				++Count;
			}
			else
			{
				Slots.Add(MakeEmptySlot(TeamId, Index));
			}
		}
	};
	FillTeam(ArenaLobbyWidget::TeamIdOrange, Snapshot.Team1Slots, Snapshot.Team1Count);
	FillTeam(ArenaLobbyWidget::TeamIdCyan, Snapshot.Team2Slots, Snapshot.Team2Count);

	TArray<APlayerState*> UnassignedPlayers;
	if (GameState)
	{
		for (APlayerState* Player : GameState->PlayerArray)
		{
			if (IsValid(Player) && !Player->IsInactive() && !Player->IsOnlyASpectator() && !SeatedPlayers.Contains(Player))
			{
				UnassignedPlayers.Add(Player);
			}
		}
	}
	UnassignedPlayers.Sort([](const APlayerState& A, const APlayerState& B)
	{
		return A.GetPlayerId() < B.GetPlayerId();
	});
	Snapshot.UnassignedCount = UnassignedPlayers.Num();
	Snapshot.TotalPlayers = Snapshot.Team1Count + Snapshot.Team2Count + Snapshot.UnassignedCount;
	Snapshot.bIsLobbyFull = (Snapshot.TotalPlayers >= Snapshot.MaxPlayers);

	for (int32 UnassignedIdx = 0; UnassignedIdx < UnassignedPlayers.Num(); ++UnassignedIdx)
	{
		Snapshot.UnassignedSlots.Add(MakeOccupiedSlot(UnassignedPlayers[UnassignedIdx], INDEX_NONE, UnassignedIdx));
	}

	if (Snapshot.UnassignedCount > 0)
	{
		TArray<FText> UnassignedNames;
		UnassignedNames.Reserve(Snapshot.UnassignedSlots.Num());
		for (const FArenaLobbySlotSnapshot& UnassignedSlot : Snapshot.UnassignedSlots)
		{
			UnassignedNames.Add(UnassignedSlot.PlayerName);
		}

		Snapshot.UnassignedStatusText = FText::Format(
			LOCTEXT("UnassignedPlayersFormat", "UNASSIGNED ({0}): {1}"),
			FText::AsNumber(Snapshot.UnassignedCount),
			FText::Join(LOCTEXT("UnassignedSeparator", ", "), UnassignedNames));
	}

	if (Snapshot.bIsStartingMatch)
	{
		Snapshot.StatusText = LOCTEXT("StatusStarting", "Starting match...");
	}
	else if (bEveryoneReady)
	{
		Snapshot.StatusText = LOCTEXT("StatusAllReady", "All players ready");
	}
	else if (Snapshot.bLocalPlayerIsHost)
	{
		Snapshot.StatusText = SeatedPlayers.Num() < 2
			? LOCTEXT("StatusWaitingForPlayers", "Waiting for players")
			: LOCTEXT("StatusWaitingForReady", "Waiting for players to ready up");
	}
	else if (Snapshot.bLocalPlayerReady)
	{
		Snapshot.StatusText = LOCTEXT("StatusReady", "Ready");
	}
	else if (Snapshot.bIsLobbyFull)
	{
		Snapshot.StatusText = LOCTEXT("StatusLobbyFull", "Lobby full");
	}

	return Snapshot;
}

const FArenaLobbySlotSnapshot* FArenaLobbySnapshot::FindSeat(const APlayerState* Player) const
{
	if (!Player)
	{
		return nullptr;
	}

	auto IsOccupant = [Player](const FArenaLobbySlotSnapshot& Seat)
	{
		return Seat.bIsOccupied && Seat.PlayerState.Get() == Player;
	};
	if (const FArenaLobbySlotSnapshot* Seat = Team1Slots.FindByPredicate(IsOccupant))
	{
		return Seat;
	}
	return Team2Slots.FindByPredicate(IsOccupant);
}

void UArenaLobbyWidget::PushSlotsToWidgets(const FArenaLobbySnapshot& Previous, bool bIsInitialSnapshot)
{
	// Match both ends against complete snapshots so the result never depends on row update order.
	auto UpdateSeat = [&](UArenaLobbySlotWidget* Widget, const FArenaLobbySlotSnapshot& Next)
	{
		if (!Widget)
		{
			return;
		}

		const FArenaLobbySlotSnapshot& Old = Widget->GetSlotSnapshot();
		if (ConflictedSeat.Get() == Widget && Old.bIsOccupied && Old.PlayerState != Next.PlayerState)
		{
			ClearSlotRequest();
		}
		const FArenaLobbySlotSnapshot* Other = nullptr;
		if (!bIsInitialSnapshot && Old.PlayerState != Next.PlayerState)
		{
			Other = Next.bIsOccupied
				? Previous.FindSeat(Next.PlayerState.Get())
				: LobbySnapshot.FindSeat(Old.PlayerState.Get());
		}
		Widget->SetSlotSnapshot(Next, bIsInitialSnapshot, Other ? Other->TeamId : INDEX_NONE,
			Other ? Other->SlotIndex : INDEX_NONE);
	};

	UArenaLobbySlotWidget* Team1Widgets[] = { Team1Slot0.Get(), Team1Slot1.Get(), Team1Slot2.Get() };
	UArenaLobbySlotWidget* Team2Widgets[] = { Team2Slot0.Get(), Team2Slot1.Get(), Team2Slot2.Get() };
	for (int32 Index = 0; Index < AArenaLobbyGameState::SlotsPerTeam; ++Index)
	{
		UpdateSeat(Team1Widgets[Index], LobbySnapshot.Team1Slots[Index]);
		UpdateSeat(Team2Widgets[Index], LobbySnapshot.Team2Slots[Index]);
	}
}

void UArenaLobbyWidget::CleanUpActiveSessions() const
{
	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		if (UCommonSessionSubsystem* SessionSubsystem = GameInstance->GetSubsystem<UCommonSessionSubsystem>())
		{
			SessionSubsystem->CleanUpSessions();
		}
	}
}

void UArenaLobbyWidget::RestoreMainLobbyFocus()
{
	if (UWidget* Target = NativeGetDesiredFocusTarget())
	{
		Target->SetFocus();
	}
}

#undef LOCTEXT_NAMESPACE
