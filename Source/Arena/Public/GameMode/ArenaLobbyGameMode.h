// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameMode.h"
#include "ArenaLobbyGameMode.generated.h"

class AArenaPlayerState;
enum class EArenaLobbySeatResult : uint8;

/**
 * Authoritative lobby game mode. Manages balanced team assignment (Team 1 Orange / Team 2 Cyan),
 * tracks the authoritative host player state on AArenaLobbyGameState, and travels into the match map.
 */
UCLASS()
class ARENA_API AArenaLobbyGameMode : public AGameMode
{
	GENERATED_BODY()

public:
	AArenaLobbyGameMode(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	//~ Begin AGameModeBase Interface
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void InitGameState() override;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	//~ End AGameModeBase Interface

	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	void StartGame();

	/**
	 * Authority and host-identity gated match start.
	 * Returns true only when travel is actually scheduled; rolls back state if ServerTravel refuses.
	 */
	UFUNCTION(BlueprintCallable, Category = "Arena|Lobby")
	bool TryStartGame(const APlayerController* RequestingPlayer);

	EArenaLobbySeatResult TryMoveToLobbySlot(AArenaPlayerState* Player, int32 TeamId, int32 SlotIndex);

	UFUNCTION(BlueprintPure, Category = "Arena|Lobby")
	bool IsStartGameRequested() const
	{
		return bStartGameRequested;
	}

#if WITH_DEV_AUTOMATION_TESTS
	/** Optional automation hook for standalone editor worlds where PIEInstanceID == -1 cannot run UWorld::SeamlessTravel. */
	TFunction<bool(UWorld*, const FString&)> StartGameTravelOverrideForTesting;
#endif

protected:
	virtual bool ExecuteStartGameTravel(UWorld* World, const FString& TargetURL);

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|Lobby", meta = (ClampMin = "2"))
	int32 MaxLobbyPlayers = 6;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|Lobby")
	TArray<uint8> LobbyTeamIds;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|Lobby")
	FString MatchTravelURL = TEXT("/Game/Maps/PVP_Resize_and_Design?listen");

private:
	void SetPreserveTeamOnLobbyPlayers(bool bPreserve) const;
	void ServerAssignTeamForPlayer(AArenaPlayerState* ArenaPlayerState);
	int32 ResolveMaxPlayerCount() const;

	bool bStartGameRequested = false;
};
