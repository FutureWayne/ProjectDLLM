// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "UI/ArenaButtonBase.h"
#include "ArenaLobbySlotWidget.generated.h"

class APlayerState;

/** Read-only business snapshot for a single player seat in the match lobby. */
USTRUCT(BlueprintType)
struct ARENA_API FArenaLobbySlotSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bIsOccupied = false;

	/** Empty seats can explain the ready lock without offering a move. */
	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bIsReadyLocked = false;

	/** Authoritative team id: 1 = Orange, 2 = Cyan, INDEX_NONE = unassigned neutral fallback. */
	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	int32 TeamId = INDEX_NONE;

	/** Zero-based seat index within the team column (0..2). */
	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	int32 SlotIndex = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	FText PlayerName;

	/** Ping in milliseconds, or -1 when empty or unavailable. */
	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	int32 PingMs = -1;

	/** True when PingMs exceeds the high-latency warning threshold. */
	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bIsHighLatency = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bIsHost = false;

	/** False until both the seat and host identity have resolved. */
	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bIsGuest = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bIsReady = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	bool bIsLocalPlayer = false;

	/** Deterministic ornamental emblem index (0..5) derived from authoritative player identity. */
	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	int32 CrestVariantIndex = 0;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Lobby")
	TWeakObjectPtr<APlayerState> PlayerState;
};

/**
 * A roster row is an actionable CommonUI button only while its seat is open.
 * The owning lobby handles requests and the Widget Blueprint owns the presentation.
 */
UCLASS(Abstract, BlueprintType, Blueprintable)
class ARENA_API UArenaLobbySlotWidget : public UArenaButtonBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	bool IsMoveTarget() const;

	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	FText GetOpenSlotPrompt() const;

	void SetMoveEnabled(bool bEnabled);

	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	void SetSlotSnapshot(const FArenaLobbySlotSnapshot& InSnapshot, bool bIsInitialSnapshot,
		int32 OtherTeamId = -1, int32 OtherSlotIndex = -1);

	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	const FArenaLobbySlotSnapshot& GetSlotSnapshot() const
	{
		return SlotSnapshot;
	}

	/** Set in the Widget Blueprint for mirrored Team 2 seats. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena|Lobby")
	bool bMirrorHorizontally = false;

	/** Fixed team id for this seat's column (1 = Orange, 2 = Cyan, INDEX_NONE = neutral). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena|Lobby")
	int32 ColumnTeamId = 1;

	/** Zero-based slot index in the column (0, 1, 2). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Arena|Lobby")
	int32 ColumnSlotIndex = 0;

protected:
	virtual void NativePreConstruct() override;
	virtual void NativeOnHovered() override;
	virtual void NativeOnUnhovered() override;
	virtual void NativeOnPressed() override;
	virtual void NativeOnReleased() override;
	virtual void NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent) override;
	virtual void NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Lobby")
	void BP_OnSlotSnapshotUpdated(const FArenaLobbySlotSnapshot& InSnapshot, bool bIsInitialSnapshot);

	/** Initial sync, a new occupant or a role change establishes a new baseline. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Lobby")
	void BP_OnGuestReadinessUpdated(const FText& StatusText, bool bReady, bool bInitial);

	/** Sent on initial sync or a change of occupant. RowDelta is destination minus source for a move. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Lobby")
	void BP_OnOccupantChanged(bool bInitial, bool bOccupied, bool bMoved, bool bChangedTeam, int32 RowDelta);

private:
	bool bNavigationFocus = false;

	UPROPERTY(Transient)
	FArenaLobbySlotSnapshot SlotSnapshot;
};
