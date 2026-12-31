// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "UObject/SoftObjectPtr.h"
#include "ArenaLobbyGameMode.generated.h"

class AArenaLobbyGameState;
class AArenaPlayerState;
class UNetConnection;
class UWorld;
enum class EArenaLobbySeatResult : uint8;
enum class ENetCloseResult : uint32;

/**
 * Authoritative lobby game mode. Enforces the 3v3 lobby player cap (host included),
 * manages balanced team assignment (Team 1 Orange / Team 2 Cyan), tracks the authoritative
 * host player state on AArenaLobbyGameState, handles host-initiated or abrupt lobby closure,
 * and travels into the match map.
 */
UCLASS()
class ARENA_API AArenaLobbyGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	AArenaLobbyGameMode(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	//~ Begin AActor Interface
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	//~ End AActor Interface

	//~ Begin AGameModeBase Interface
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void InitGameState() override;
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual APlayerController* Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
		const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void HandleSeamlessTravelPlayer(AController*& Controller) override;
	virtual void Logout(AController* Exiting) override;
	//~ End AGameModeBase Interface

	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	void StartGame();

	/** Accept a host request to begin the countdown. Travel is committed only at expiry. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	bool TryStartGame(const APlayerController* RequestingPlayer);

#if !UE_BUILD_SHIPPING
	/** Start one test countdown for the local host without changing normal guest readiness. */
	bool TryStartSoloGame();
#endif

	/**
	 * Authority and host-identity gated lobby closure.
	 * Immediately rejects new joins, disconnects remote guests with a host-left reason,
	 * dissolves the hosted online session, and returns the host to FrontEndMap.
	 */
	bool TryCloseLobbyByHost(const APlayerController* RequestingPlayer, const TSoftObjectPtr<UWorld>& FrontEndMap);

	EArenaLobbySeatResult TryMoveToLobbySlot(AArenaPlayerState* Player, int32 TeamId, int32 SlotIndex);
	bool TrySetLobbyReady(AArenaPlayerState* Player, bool bReady);

	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	bool IsStartGameRequested() const
	{
		return bStartGameRequested;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	bool IsLobbyClosed() const
	{
		return bLobbyClosed;
	}

	/** Current lobby occupancy including active players, pending logins, and welcomed connections. */
	int32 GetCurrentLobbyOccupancy(const UNetConnection* ExcludingConnection = nullptr) const;

	/** Returns true when no additional players can be admitted into the lobby. */
	bool IsLobbyAtCapacity(const UNetConnection* ExcludingConnection = nullptr) const;

	static FString GetLobbyFullErrorMessage();
	static FString GetLobbyClosedErrorMessage();
	static FString GetLobbyStartingErrorMessage();
	static FString GetLobbySpectatorRejectedErrorMessage();

#if WITH_DEV_AUTOMATION_TESTS
	void FinishCountdownForTesting() { FinishCountdown(false); }

	/** Optional automation hook for standalone editor worlds where PIEInstanceID == -1 cannot run UWorld::SeamlessTravel. */
	TFunction<bool(UWorld*, const FString&)> StartGameTravelOverrideForTesting;

	/** Optional automation hook to observe host exit travel without tearing down a standalone test world. */
	TFunction<void(UWorld*, const TSoftObjectPtr<UWorld>&)> HostCloseTravelOverrideForTesting;
#endif

protected:
	virtual bool ExecuteStartGameTravel(UWorld* World, const FString& TargetURL);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|Lobby", meta = (ClampMin = "2", ClampMax = "6"))
	int32 MaxLobbyPlayers = 6;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|Lobby")
	TArray<uint8> LobbyTeamIds;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|Lobby")
	FString MatchTravelURL = TEXT("/Game/Maps/PVP_Resize_and_Design?listen");

private:
	bool IsAdmissionLocked() const;
	bool TryBeginCountdown(const APlayerController* RequestingPlayer, bool bSolo);
	bool IsRosterReady(const AArenaLobbyGameState& Lobby, bool bSolo) const;
	void FinishCountdown(bool bSolo);
	bool TryTravelToMatch(UWorld* World);
	void RejectPendingJoins();
	void RejectConnection(UNetConnection* Connection, const FString& FailureMessage, ENetCloseResult CloseResult) const;
	void SetPreserveTeamOnLobbyPlayers(bool bPreserve) const;
	void RegisterLobbyPlayer(APlayerController* NewPlayer, bool bAnnounceJoin);
	bool ServerAssignTeamForPlayer(AArenaPlayerState* ArenaPlayerState);
	int32 ResolveMaxPlayerCount() const;
	void CloseLobbyOnHostDeparture(bool bMarkVoluntarilyLeaving);
	void DisconnectRemoteClientsForLobbyClose() const;
	void RejectRemotePlayerController(APlayerController* RemotePlayer, const FString& FailureMessage, ENetCloseResult CloseResult) const;

	TSet<TWeakObjectPtr<APlayerController>> PendingPostLoginControllers;
	bool bStartGameRequested = false;
	bool bLobbyClosed = false;
};
