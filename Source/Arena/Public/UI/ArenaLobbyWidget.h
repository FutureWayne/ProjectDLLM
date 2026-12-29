// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CommonInputTypeEnum.h"
#include "Engine/DataTable.h"
#include "Input/UIActionBindingHandle.h"
#include "UI/ArenaActivatableWidget.h"
#include "UI/ArenaLobbySlotWidget.h"
#include "ArenaLobbyWidget.generated.h"

class AArenaLobbyGameState;
class AArenaPlayerState;
class UArenaBoundActionButton;
class UArenaMenuNavButton;
class UArenaTabListWidgetBase;
class UCommonBoundActionBar;
class UCommonButtonBase;
class UUserWidget;
class UWidget;
class UWorld;

/** Read-only business snapshot for the entire B2 match lobby screen. */
USTRUCT(BlueprintType)
struct ARENA_API FArenaLobbySnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	int32 TotalPlayers = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	int32 MaxPlayers = 6;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	int32 PlayersPerTeam = 3;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	int32 Team1Count = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	int32 Team2Count = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	int32 UnassignedCount = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bLocalPlayerIsHost = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bLocalPlayerReady = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bCanUseLobbyAction = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bIsCountingDown = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	FText CountdownText;

	int32 CountdownSeconds = INDEX_NONE;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bIsStartingMatch = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bIsLobbyFull = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bControlsOverlayOpen = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bControlsShowGamepad = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	FText StatusText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	FText UnassignedStatusText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	TArray<FArenaLobbySlotSnapshot> Team1Slots;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	TArray<FArenaLobbySlotSnapshot> Team2Slots;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	TArray<FArenaLobbySlotSnapshot> UnassignedSlots;

	const FArenaLobbySlotSnapshot* FindSeat(const APlayerState* Player) const;
};

/**
 * Lobby screen controller (MVC).
 * Subscribes to authoritative lobby GameState and PlayerState team events, registers CommonUI actions
 * for the shared W_BottomActionBar / W_BoundActionButton, drives the shared W_HorizontalTabList /
 * W_ArenaButtonTab for the Controls overlay, handles authority+host gated Start Game, and routes
 * Leave Lobby through the generic CommonMessaging confirmation dialog and session cleanup.
 * Layout, colors (via UArenaUIColorLibrary), materials, and animations live strictly in WBP.
 */
UCLASS(Abstract, BlueprintType, Blueprintable)
class ARENA_API UArenaLobbyWidget : public UArenaActivatableWidget
{
	GENERATED_BODY()

public:
	UArenaLobbyWidget(const FObjectInitializer& ObjectInitializer);

	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	void RequestStartGame();

	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	void RequestLeaveLobby();

	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	void ToggleControlsOverlay();

	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	void OpenControlsOverlay();

	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	void CloseControlsOverlay();

	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	void SetControlsTabGamepad(bool bInShowGamepad);

	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	void RefreshLobbySnapshot(bool bIsInitialSnapshot);

	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	const FArenaLobbySnapshot& GetLobbySnapshot() const
	{
		return LobbySnapshot;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	bool IsControlsOverlayOpen() const
	{
		return bControlsOverlayOpen;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	bool IsUsingGamepad() const;

	/** Resolves the underlying UCommonBoundActionBar inside the shared W_BottomActionBar widget. */
	UCommonBoundActionBar* ResolveCommonBoundActionBar() const;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|Lobby")
	TSoftObjectPtr<UWorld> FrontEndMapReference;

protected:
	//~ Begin UUserWidget Interface
	virtual void NativePreConstruct() override;
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	//~ End UUserWidget Interface

	//~ Begin UCommonActivatableWidget Interface
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual bool NativeOnHandleBackAction() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	//~ End UCommonActivatableWidget Interface

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Lobby")
	void BP_OnLobbySnapshotUpdated(const FArenaLobbySnapshot& Snapshot, bool bIsInitialSnapshot);

	/** Local input only. Server snapshots never dispatch click feedback. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Lobby")
	void BP_OnReadyRequested(bool bReady);

	/** Confirmed local guest state. Initial snapshots and identity changes are not new confirmations. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Lobby")
	void BP_OnLocalReadinessUpdated(bool bReady, bool bInitial);

	/** Shared feedback for a locked or taken seat. A null seat dismisses the message. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Lobby")
	void BP_OnSlotConflict(UArenaLobbySlotWidget* Seat, int32 TeamId, const FText& Message);

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Lobby")
	void BP_OnControlsOverlayChanged(bool bIsOpen, bool bShowGamepad);

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Lobby")
	void BP_OnInputMethodChanged(bool bIsGamepad);

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UArenaMenuNavButton> StartGameButton;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UUserWidget> BottomActionBar;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UArenaMenuNavButton> ControlsBackButton;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UArenaTabListWidgetBase> ControlsTabList;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UArenaLobbySlotWidget> Team1Slot0;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UArenaLobbySlotWidget> Team1Slot1;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UArenaLobbySlotWidget> Team1Slot2;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UArenaLobbySlotWidget> Team2Slot0;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UArenaLobbySlotWidget> Team2Slot1;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby", meta = (BindWidgetOptional))
	TObjectPtr<UArenaLobbySlotWidget> Team2Slot2;

	/** CommonUI action row displayed in W_BottomActionBar for opening/closing Controls (F1 / Gamepad Y). */
	UPROPERTY(EditDefaultsOnly, Category = "Arena|Lobby", meta = (RowType = "/Script/CommonUI.CommonInputActionDataBase"))
	FDataTableRowHandle ControlsActionData;

	/** Keyboard chat uses the same CommonUI action row as the combat hints. */
	UPROPERTY(EditDefaultsOnly, Category = "Arena|Lobby", meta = (RowType = "/Script/CommonUI.CommonInputActionDataBase"))
	FDataTableRowHandle ChatActionData;

	/** CommonUI action row displayed in W_BottomActionBar for leaving the lobby (ESC / Gamepad B, destructive). */
	UPROPERTY(EditDefaultsOnly, Category = "Arena|Lobby", meta = (RowType = "/Script/CommonUI.CommonInputActionDataBase"))
	FDataTableRowHandle LeaveLobbyActionData;

	/** CommonUI action row displayed in W_BottomActionBar while Controls overlay is open (ESC / Gamepad B, non-destructive). */
	UPROPERTY(EditDefaultsOnly, Category = "Arena|Lobby", meta = (RowType = "/Script/CommonUI.CommonInputActionDataBase"))
	FDataTableRowHandle CloseControlsActionData;

	/** Shared tab button class (W_ArenaButtonTab) used by ControlsTabList. */
	UPROPERTY(EditDefaultsOnly, Category = "Arena|Lobby")
	TSubclassOf<UCommonButtonBase> ControlsTabButtonClass;

	/** High latency warning threshold in milliseconds. */
	UPROPERTY(EditDefaultsOnly, Category = "Arena|Lobby", meta = (ClampMin = "1"))
	int32 HighLatencyThresholdMs = 120;

	/** Periodic refresh interval in seconds for ping and fallback player state updates. */
	UPROPERTY(EditDefaultsOnly, Category = "Arena|Lobby", meta = (ClampMin = "0.1"))
	float RefreshIntervalSeconds = 0.5f;

private:
	void HandleLobbyAction();
	void ClearReadyRequest();
	void HandleReadyTimeout();
	void UpdateLobbyAction(const FArenaLobbySnapshot& Previous, bool bIsInitialSnapshot);
	bool IsTravelingToMatch() const;
	void HandleSlotClicked(UArenaLobbySlotWidget* SeatButton);
	void HandleSlotTaken(TWeakObjectPtr<UArenaLobbySlotWidget> RequestedSeat);
	void ClearSlotRequest();
	void UpdateSlotInteraction();

	void ApplyButtonMetadata();
	void RegisterLobbyActions();
	void UpdateChatAction();
	void HandleChatAction();
	void UpdateActionBarBindingsForOverlay();
	void EnsureControlsTabsRegistered();
	void SyncControlsTabSelection();
	void BindWorldListeners();
	void UnbindWorldListeners();
	void SyncTeamObservers();
	void UnbindAllTeamObservers();
	void HandleLobbyStateChanged();
	void HandleRefreshTimer();
	void RefreshCountdown();
	void HandleInputMethodChanged(ECommonInputType CurrentInputType);
	void HandleBackOrLeaveAction();

	UFUNCTION()
	void HandleControlsTabSelected(FName TabId);

	UFUNCTION()
	void HandleObservedTeamChanged(UObject* TeamAgent, int32 OldTeamId, int32 NewTeamId);

	bool IsLocalPlayerAuthoritativeHost() const;
	UWidget* FindSafeBottomBarFocusTarget() const;
	FArenaLobbySnapshot BuildLobbySnapshot() const;
	void PushSlotsToWidgets(const FArenaLobbySnapshot& Previous, bool bIsInitialSnapshot);
	void CleanUpActiveSessions() const;
	void RestoreMainLobbyFocus();

	UPROPERTY(Transient)
	FArenaLobbySnapshot LobbySnapshot;

	FUIActionBindingHandle ControlsActionHandle;
	FUIActionBindingHandle ChatActionHandle;
	FUIActionBindingHandle LeaveLobbyActionHandle;
	FUIActionBindingHandle CloseControlsActionHandle;

	TWeakObjectPtr<AArenaLobbyGameState> ObservedLobbyGameState;
	TWeakObjectPtr<AArenaPlayerState> ReadyRequester;
	uint32 ReadyRequestGeneration = 0;
	FTimerHandle ReadyTimeoutHandle;
	TWeakObjectPtr<AArenaPlayerState> SlotRequester;
	TWeakObjectPtr<UArenaLobbySlotWidget> ConflictedSeat;
	FDelegateHandle LobbyStateChangedHandle;
	FDelegateHandle InputMethodChangedHandle;
	TArray<TWeakObjectPtr<AArenaPlayerState>> ObservedPlayerStates;
	FTimerHandle RefreshTimerHandle;
	FTimerHandle CountdownRefreshHandle;

	bool bControlsOverlayOpen = false;
	bool bControlsShowGamepad = false;
	bool bListenersBound = false;
	bool bActionsRegistered = false;
	bool bSyncingControlsTab = false;
};
