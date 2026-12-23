// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "GameFramework/GameState.h"
#include "TimerManager.h"
#include "ArenaLobbyGameState.generated.h"

class APlayerState;
class AArenaPlayerState;

DECLARE_MULTICAST_DELEGATE(FArenaLobbyStateChangedNative);

enum class EArenaLobbySeatResult : uint8
{
	Rejected,
	Taken,
	Seated
};

/**
 * Authoritative replicated lobby state shared by the listen server host and all connected guests.
 * Tracks the authoritative host PlayerState and maximum player capacity, and notifies listeners
 * whenever roster membership or lobby metadata changes.
 */
UCLASS()
class ARENA_API AArenaLobbyGameState : public AGameState
{
	GENERATED_BODY()

public:
	AArenaLobbyGameState(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	//~ Begin UObject Interface
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	//~ End UObject Interface

	//~ Begin AActor Interface
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	//~ End AActor Interface

	//~ Begin AGameStateBase Interface
	virtual void AddPlayerState(APlayerState* PlayerState) override;
	virtual void RemovePlayerState(APlayerState* PlayerState) override;
	//~ End AGameStateBase Interface

	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	APlayerState* GetHostPlayerState() const
	{
		return HostPlayerState;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	int32 GetMaxPlayerCount() const
	{
		return MaxPlayerCount;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	bool IsLobbyClosed() const
	{
		return bLobbyClosed;
	}

	/** Authority only. Updates the replicated host PlayerState reference. */
	void SetHostPlayerState(APlayerState* InHostPlayerState);

	/** Authority only. Updates the replicated lobby player cap. */
	void SetMaxPlayerCount(int32 InMaxPlayerCount);

	/** Authority only. Marks the lobby as closed by host departure. */
	void SetLobbyClosed(bool bInLobbyClosed);

	/** Fixed columns in the 3v3 lobby. Empty rows are never compacted. */
	static constexpr int32 SlotsPerTeam = 3;
	APlayerState* GetSlotOccupant(int32 TeamId, int32 SlotIndex) const;
	int32 GetOccupiedSeatCount() const;
	bool HasLobbySlot(const APlayerState* Player) const;
	EArenaLobbySeatResult TrySeatPlayer(AArenaPlayerState* Player, int32 TeamId, int32 SlotIndex);
	void ReleaseSlot(APlayerState* Player);

	/** Guests choose ready explicitly. The host's readiness follows AreAllPlayersReady. */
	bool IsPlayerReady(const APlayerState* Player) const;
	bool AreAllPlayersReady() const;
	bool IsCountingDown() const { return CountdownEndServerTime > 0.0; }
	int32 GetCountdownSecondsRemaining() const;
	uint32 GetCountdownGeneration() const { return CountdownGeneration; }

	/** Broadcast whenever lobby membership, roles, readiness or countdown phase changes. */
	FArenaLobbyStateChangedNative OnLobbyStateChanged;

private:
	friend class AArenaLobbyGameMode;

	void SetPlayerReady(APlayerState* Player, bool bReady);
	void BeginCountdown(const FTimerDelegate& OnElapsed);
	void ClearCountdown();

	FTimerHandle CountdownTimer;
	static constexpr int32 CountdownDurationSeconds = 10;

	UFUNCTION()
	void OnRep_StartState();

	UPROPERTY(ReplicatedUsing = OnRep_StartState)
	TArray<TObjectPtr<APlayerState>> ReadyPlayers;

	UPROPERTY(ReplicatedUsing = OnRep_StartState)
	double CountdownEndServerTime = 0.0;

	/** Discard in-flight input from before a countdown, even if that countdown was cancelled. */
	UPROPERTY(Replicated)
	uint32 CountdownGeneration = 0;

	int32 GetSeatIndex(int32 TeamId, int32 SlotIndex) const;

	UFUNCTION()
	void OnRep_Seats();

	/** Replicate the whole seating chart on one actor, independent of player array order. */
	UPROPERTY(ReplicatedUsing = OnRep_Seats)
	TArray<TObjectPtr<APlayerState>> Seats;

	UFUNCTION()
	void OnRep_HostPlayerState();

	UFUNCTION()
	void OnRep_MaxPlayerCount();

	UFUNCTION()
	void OnRep_LobbyClosed();

	UPROPERTY(ReplicatedUsing = OnRep_HostPlayerState)
	TObjectPtr<APlayerState> HostPlayerState;

	UPROPERTY(ReplicatedUsing = OnRep_MaxPlayerCount)
	int32 MaxPlayerCount = 6;

	UPROPERTY(ReplicatedUsing = OnRep_LobbyClosed)
	bool bLobbyClosed = false;
};
