// Copyright Ludens Studio. All Rights Reserved.

#include "GameMode/ArenaLobbyGameMode.h"

#include "ArenaLogChannels.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameState/ArenaLobbyGameState.h"
#include "Player/ArenaPlayerState.h"
#include "Teams/ArenaTeamAgentInterface.h"

AArenaLobbyGameMode::AArenaLobbyGameMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	GameStateClass = AArenaLobbyGameState::StaticClass();
	PlayerStateClass = AArenaPlayerState::StaticClass();
	bUseSeamlessTravel = true;
	LobbyTeamIds = { 1, 2 };
}

void AArenaLobbyGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	bStartGameRequested = false;
}

void AArenaLobbyGameMode::InitGameState()
{
	Super::InitGameState();

	if (AArenaLobbyGameState* LobbyGameState = GetGameState<AArenaLobbyGameState>())
	{
		LobbyGameState->SetMaxPlayerCount(ResolveMaxPlayerCount());
	}
}

void AArenaLobbyGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);

	if (!NewPlayer)
	{
		return;
	}

	if (AArenaLobbyGameState* LobbyGameState = GetGameState<AArenaLobbyGameState>())
	{
		if (NewPlayer->IsLocalController() && NewPlayer->PlayerState)
		{
			LobbyGameState->SetHostPlayerState(NewPlayer->PlayerState);
		}
	}

	if (AArenaPlayerState* ArenaPlayerState = NewPlayer->GetPlayerState<AArenaPlayerState>())
	{
		ServerAssignTeamForPlayer(ArenaPlayerState);
	}
}

void AArenaLobbyGameMode::Logout(AController* Exiting)
{
	if (AArenaLobbyGameState* LobbyGameState = GetGameState<AArenaLobbyGameState>())
	{
		if (Exiting)
		{
			LobbyGameState->ReleaseSlot(Exiting->PlayerState);
		}
		if (Exiting && Exiting->PlayerState && LobbyGameState->GetHostPlayerState() == Exiting->PlayerState)
		{
			LobbyGameState->SetHostPlayerState(nullptr);
		}
	}

	Super::Logout(Exiting);
}

void AArenaLobbyGameMode::StartGame()
{
	// Preserve the Blueprint entry point without bypassing caller validation.
	const AArenaLobbyGameState* LobbyState = GetGameState<AArenaLobbyGameState>();
	const APlayerState* Host = LobbyState ? LobbyState->GetHostPlayerState() : nullptr;
	TryStartGame(Host ? Host->GetPlayerController() : nullptr);
}

bool AArenaLobbyGameMode::TryStartGame(const APlayerController* RequestingPlayer)
{
	if (!HasAuthority() || bStartGameRequested || !IsValid(RequestingPlayer) || !RequestingPlayer->HasAuthority())
	{
		return false;
	}

	const AArenaLobbyGameState* LobbyState = GetGameState<AArenaLobbyGameState>();
	const APlayerState* Host = LobbyState ? LobbyState->GetHostPlayerState() : nullptr;
	if (!IsValid(Host) || RequestingPlayer->PlayerState != Host || !RequestingPlayer->IsLocalController())
	{
		UE_LOG(LogArena, Verbose, TEXT("AArenaLobbyGameMode::TryStartGame rejected non-host controller %s."), *GetNameSafe(RequestingPlayer));
		return false;
	}

	UWorld* World = GetWorld();
	if (!World || !World->NextURL.IsEmpty() || World->IsInSeamlessTravel())
	{
		return false;
	}

	bStartGameRequested = true;
	bUseSeamlessTravel = true;
	SetPreserveTeamOnLobbyPlayers(true);

	const FString TargetURL = MatchTravelURL.IsEmpty()
		? TEXT("/Game/Maps/PVP_Resize_and_Design?listen")
		: MatchTravelURL;

	UE_LOG(LogArena, Log, TEXT("AArenaLobbyGameMode::TryStartGame traveling to %s"), *TargetURL);
	if (!ExecuteStartGameTravel(World, TargetURL))
	{
		bStartGameRequested = false;
		SetPreserveTeamOnLobbyPlayers(false);
		UE_LOG(LogArena, Log, TEXT("AArenaLobbyGameMode::TryStartGame travel to %s was refused; rolled back lobby start state."), *TargetURL);
		return false;
	}

	return true;
}

bool AArenaLobbyGameMode::ExecuteStartGameTravel(UWorld* World, const FString& TargetURL)
{
	if (!World)
	{
		return false;
	}

#if WITH_DEV_AUTOMATION_TESTS
	if (StartGameTravelOverrideForTesting)
	{
		return StartGameTravelOverrideForTesting(World, TargetURL);
	}
#endif

	const bool bTravelAccepted = World->ServerTravel(TargetURL, false, false);
	return bTravelAccepted && (!World->NextURL.IsEmpty() || World->IsInSeamlessTravel());
}

void AArenaLobbyGameMode::SetPreserveTeamOnLobbyPlayers(bool bPreserve) const
{
	if (!GameState)
	{
		return;
	}

	for (APlayerState* PlayerState : GameState->PlayerArray)
	{
		if (AArenaPlayerState* ArenaPlayerState = Cast<AArenaPlayerState>(PlayerState))
		{
			const int32 PlayerTeamId = ArenaPlayerState->GetTeamId();
			const bool bShouldPreserve = bPreserve
				&& !ArenaPlayerState->IsInactive()
				&& !ArenaPlayerState->IsOnlyASpectator()
				&& PlayerTeamId != INDEX_NONE
				&& LobbyTeamIds.Contains(static_cast<uint8>(PlayerTeamId));
			ArenaPlayerState->SetPreserveTeamOnNextTravel(bShouldPreserve);
		}
	}
}

EArenaLobbySeatResult AArenaLobbyGameMode::TryMoveToLobbySlot(AArenaPlayerState* Player, int32 TeamId, int32 SlotIndex)
{
	AArenaLobbyGameState* LobbyState = GetGameState<AArenaLobbyGameState>();
	const UWorld* World = GetWorld();
	if (!HasAuthority() || !LobbyState || !IsValid(Player) || !LobbyState->HasLobbySlot(Player)
		|| bStartGameRequested || !World || !World->NextURL.IsEmpty() || World->IsInSeamlessTravel()
		|| (TeamId != 1 && TeamId != 2) || !LobbyTeamIds.Contains(static_cast<uint8>(TeamId)))
	{
		return EArenaLobbySeatResult::Rejected;
	}
	return LobbyState->TrySeatPlayer(Player, TeamId, SlotIndex);
}

void AArenaLobbyGameMode::ServerAssignTeamForPlayer(AArenaPlayerState* ArenaPlayerState)
{
	AArenaLobbyGameState* LobbyState = GetGameState<AArenaLobbyGameState>();
	if (!HasAuthority() || !LobbyState || !ArenaPlayerState)
	{
		return;
	}

	if (ArenaPlayerState->IsOnlyASpectator())
	{
		LobbyState->ReleaseSlot(ArenaPlayerState);
		ArenaPlayerState->SetGenericTeamId(FGenericTeamId::NoTeam);
		return;
	}

	if (LobbyState->HasLobbySlot(ArenaPlayerState))
	{
		return;
	}

	const int32 ExistingTeamId = ArenaPlayerState->GetTeamId();
	const int32 Capacity = FMath::Min(AArenaLobbyGameState::SlotsPerTeam, LobbyState->GetMaxPlayerCount() / 2);
	int32 BestTeam = INDEX_NONE;
	int32 BestSlot = INDEX_NONE;
	int32 LowestCount = Capacity;
	for (uint8 TeamId : LobbyTeamIds)
	{
		if (TeamId != 1 && TeamId != 2)
		{
			continue;
		}

		int32 Count = 0;
		int32 FirstOpen = INDEX_NONE;
		for (int32 Index = 0; Index < Capacity; ++Index)
		{
			if (LobbyState->GetSlotOccupant(TeamId, Index))
			{
				++Count;
			}
			else if (FirstOpen == INDEX_NONE)
			{
				FirstOpen = Index;
			}
		}
		if (FirstOpen == INDEX_NONE)
		{
			continue;
		}

		if (TeamId == ExistingTeamId || Count < LowestCount || (Count == LowestCount && TeamId < BestTeam))
		{
			BestTeam = TeamId;
			BestSlot = FirstOpen;
			LowestCount = Count;
			if (TeamId == ExistingTeamId)
			{
				break;
			}
		}
	}

	if (BestSlot == INDEX_NONE || LobbyState->TrySeatPlayer(ArenaPlayerState, BestTeam, BestSlot) != EArenaLobbySeatResult::Seated)
	{
		ArenaPlayerState->SetGenericTeamId(FGenericTeamId::NoTeam);
	}
}

int32 AArenaLobbyGameMode::ResolveMaxPlayerCount() const
{
	return FMath::Max(2, MaxLobbyPlayers);
}
