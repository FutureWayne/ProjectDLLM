// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaLobbySlotWidget.h"

#include "Input/Events.h"
#include "InputCoreTypes.h"

#define LOCTEXT_NAMESPACE "ArenaLobbySlot"

bool UArenaLobbySlotWidget::IsMoveTarget() const
{
	return !SlotSnapshot.bIsOccupied && IsInteractionEnabled() && (IsHovered() || bNavigationFocus || IsPressed());
}

FText UArenaLobbySlotWidget::GetOpenSlotPrompt() const
{
	if (!IsMoveTarget())
	{
		return LOCTEXT("OpenSlot", "OPEN SLOT");
	}
	return SlotSnapshot.bIsReadyLocked ? LOCTEXT("SeatLocked", "SEAT LOCKED") : LOCTEXT("MoveHere", "MOVE HERE");
}

void UArenaLobbySlotWidget::SetMoveEnabled(bool bEnabled)
{
	const bool bCanMove = bEnabled && !SlotSnapshot.bIsOccupied;
	SetIsInteractionEnabled(bCanMove);
	SetIsFocusable(bCanMove);
	if (!bCanMove)
	{
		bNavigationFocus = false;
	}
}

void UArenaLobbySlotWidget::NativeOnHovered()
{
	Super::NativeOnHovered();
	BP_OnSlotSnapshotUpdated(SlotSnapshot, false);
}

void UArenaLobbySlotWidget::NativeOnUnhovered()
{
	Super::NativeOnUnhovered();
	BP_OnSlotSnapshotUpdated(SlotSnapshot, false);
}

void UArenaLobbySlotWidget::NativeOnPressed()
{
	Super::NativeOnPressed();
	BP_OnSlotSnapshotUpdated(SlotSnapshot, false);
}

void UArenaLobbySlotWidget::NativeOnReleased()
{
	Super::NativeOnReleased();
	BP_OnSlotSnapshotUpdated(SlotSnapshot, false);
}

void UArenaLobbySlotWidget::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);
	bNavigationFocus = InFocusEvent.GetCause() == EFocusCause::Navigation;
	BP_OnSlotSnapshotUpdated(SlotSnapshot, false);
}

void UArenaLobbySlotWidget::NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnRemovedFromFocusPath(InFocusEvent);
	bNavigationFocus = false;
	BP_OnSlotSnapshotUpdated(SlotSnapshot, false);
}

FReply UArenaLobbySlotWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (IsInteractionEnabled() && !InKeyEvent.IsRepeat() && (Key == EKeys::Enter || Key == EKeys::SpaceBar))
	{
		HandleButtonClicked();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UArenaLobbySlotWidget::NativePreConstruct()
{
	Super::NativePreConstruct();

	SlotSnapshot.TeamId = ColumnTeamId;
	SlotSnapshot.SlotIndex = ColumnSlotIndex;
	BP_OnSlotSnapshotUpdated(SlotSnapshot, true);
}

void UArenaLobbySlotWidget::SetSlotSnapshot(const FArenaLobbySlotSnapshot& InSnapshot, bool bIsInitialSnapshot,
	int32 OtherTeamId, int32 OtherSlotIndex)
{
	const bool bChanged = SlotSnapshot.bIsOccupied != InSnapshot.bIsOccupied
		|| SlotSnapshot.PlayerState != InSnapshot.PlayerState;
	const bool bInitialReadiness = bIsInitialSnapshot || bChanged || SlotSnapshot.bIsGuest != InSnapshot.bIsGuest;
	const bool bReadinessChanged = InSnapshot.bIsGuest && SlotSnapshot.bIsReady != InSnapshot.bIsReady;
	SlotSnapshot = InSnapshot;
	BP_OnSlotSnapshotUpdated(SlotSnapshot, bIsInitialSnapshot);

	if (bInitialReadiness || bReadinessChanged)
	{
		FText StatusText;
		if (SlotSnapshot.bIsGuest)
		{
			StatusText = SlotSnapshot.bIsReady ? LOCTEXT("GuestReady", "READY") : LOCTEXT("GuestNotReady", "NOT READY");
		}
		BP_OnGuestReadinessUpdated(StatusText, SlotSnapshot.bIsReady, bInitialReadiness);
	}

	if (bIsInitialSnapshot || bChanged)
	{
		const bool bMoved = !bIsInitialSnapshot && OtherTeamId != INDEX_NONE && OtherSlotIndex != INDEX_NONE;
		const int32 RowDelta = SlotSnapshot.bIsOccupied
			? SlotSnapshot.SlotIndex - OtherSlotIndex
			: OtherSlotIndex - SlotSnapshot.SlotIndex;
		BP_OnOccupantChanged(bIsInitialSnapshot, SlotSnapshot.bIsOccupied, bMoved,
			bMoved && OtherTeamId != SlotSnapshot.TeamId, bMoved ? RowDelta : 0);
	}
}

#undef LOCTEXT_NAMESPACE
