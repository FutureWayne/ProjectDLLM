// Copyright Ludens Studio. All Rights Reserved.

#include "GameMode/ArenaLobbyGameMode.h"

#include "ArenaLogChannels.h"
#include "CommonSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameState/ArenaLobbyGameState.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Net/Core/Connection/NetCloseResult.h"
#include "Net/DataChannel.h"
#include "Player/ArenaPlayerState.h"
#include "System/ArenaDevelopmentStatics.h"
#include "Teams/ArenaTeamAgentInterface.h"
#include "TimerManager.h"

#if !UE_BUILD_SHIPPING
namespace ArenaLobbyDebug
{
	void StartSolo(UWorld* InWorld)
	{
		UWorld* World = UArenaDevelopmentStatics::ResolveCommandWorld(InWorld);
		AArenaLobbyGameMode* Mode = IsValid(World) && World->IsGameWorld() ? World->GetAuthGameMode<AArenaLobbyGameMode>() : nullptr;
		if (!IsValid(Mode) || !Mode->TryStartSoloGame())
		{
			UE_LOG(LogArena, Display, TEXT("Arena.UI.Lobby.StartSolo requires an idle lobby with only the seated local host and no joining clients."));
		}
	}

	FAutoConsoleCommandWithWorld StartSoloCommand(
		TEXT("Arena.UI.Lobby.StartSolo"),
		TEXT("Start the match countdown as the only player in a local or listen-server lobby."),
		FConsoleCommandWithWorldDelegate::CreateStatic(&StartSolo),
		ECVF_Cheat);
}
#endif

AArenaLobbyGameMode::AArenaLobbyGameMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	GameStateClass = AArenaLobbyGameState::StaticClass();
	PlayerStateClass = AArenaPlayerState::StaticClass();
	bUseSeamlessTravel = true;
	LobbyTeamIds = { 1, 2 };
}

void AArenaLobbyGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	const UWorld* World = GetWorld();
	const bool bIsNormalMatchTravel = bStartGameRequested || (World && World->IsInSeamlessTravel());
	if (HasAuthority() && !bLobbyClosed && !bIsNormalMatchTravel && World)
	{
		const bool bHostExitingGame = EndPlayReason == EEndPlayReason::Quit
			|| (GetNetMode() == NM_ListenServer && World->GetNetDriver() != nullptr);
		if (bHostExitingGame)
		{
			CloseLobbyOnHostDeparture(/*bMarkVoluntarilyLeaving=*/false);
		}
	}

	PendingPostLoginControllers.Reset();

	Super::EndPlay(EndPlayReason);
}

void AArenaLobbyGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	bStartGameRequested = false;
	bLobbyClosed = false;
	PendingPostLoginControllers.Reset();

	// Scope the 3v3 player cap to this lobby's GameSession instance without mutating global MaxPlayers config.
	if (GameSession)
	{
		GameSession->MaxPlayers = ResolveMaxPlayerCount();
	}
}

void AArenaLobbyGameMode::InitGameState()
{
	Super::InitGameState();

	if (AArenaLobbyGameState* LobbyGameState = GetGameState<AArenaLobbyGameState>())
	{
		LobbyGameState->SetMaxPlayerCount(ResolveMaxPlayerCount());
		LobbyGameState->SetLobbyClosed(bLobbyClosed);
	}
}

void AArenaLobbyGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	if (bLobbyClosed || IsAdmissionLocked())
	{
		ErrorMessage = bLobbyClosed ? GetLobbyClosedErrorMessage() : GetLobbyStartingErrorMessage();
		FGameModeEvents::GameModePreLoginEvent.Broadcast(this, UniqueId, ErrorMessage);
		return;
	}

	if (IsLobbyAtCapacity())
	{
		ErrorMessage = GetLobbyFullErrorMessage();
		FGameModeEvents::GameModePreLoginEvent.Broadcast(this, UniqueId, ErrorMessage);
		return;
	}

	if (UGameplayStatics::GetIntOption(Options, TEXT("SpectatorOnly"), 0) != 0)
	{
		ErrorMessage = GetLobbySpectatorRejectedErrorMessage();
		FGameModeEvents::GameModePreLoginEvent.Broadcast(this, UniqueId, ErrorMessage);
		return;
	}

	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
}

APlayerController* AArenaLobbyGameMode::Login(UPlayer* NewPlayer, ENetRole InRemoteRole, const FString& Portal,
	const FString& Options, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	if (bLobbyClosed || IsAdmissionLocked())
	{
		ErrorMessage = bLobbyClosed ? GetLobbyClosedErrorMessage() : GetLobbyStartingErrorMessage();
		return nullptr;
	}

	const UNetConnection* IncomingConnection = Cast<UNetConnection>(NewPlayer);
	if (IsLobbyAtCapacity(IncomingConnection))
	{
		ErrorMessage = GetLobbyFullErrorMessage();
		return nullptr;
	}

	if (UGameplayStatics::GetIntOption(Options, TEXT("SpectatorOnly"), 0) != 0)
	{
		ErrorMessage = GetLobbySpectatorRejectedErrorMessage();
		return nullptr;
	}

	APlayerController* NewPlayerController = Super::Login(NewPlayer, InRemoteRole, Portal, Options, UniqueId, ErrorMessage);
	if (NewPlayerController)
	{
		PendingPostLoginControllers.Add(NewPlayerController);
	}
	return NewPlayerController;
}

void AArenaLobbyGameMode::PostLogin(APlayerController* NewPlayer)
{
	if (NewPlayer)
	{
		PendingPostLoginControllers.Remove(NewPlayer);
	}

	Super::PostLogin(NewPlayer);

	if (!NewPlayer)
	{
		return;
	}

	if (bLobbyClosed && !NewPlayer->IsLocalController())
	{
		RejectRemotePlayerController(NewPlayer, GetLobbyClosedErrorMessage(), ENetCloseResult::HostClosedConnection);
		return;
	}

	if (IsAdmissionLocked() && !NewPlayer->IsLocalController())
	{
		RejectRemotePlayerController(NewPlayer, GetLobbyStartingErrorMessage(), ENetCloseResult::JoinFailure);
		return;
	}

	RegisterLobbyPlayer(NewPlayer, true);
}

void AArenaLobbyGameMode::HandleSeamlessTravelPlayer(AController*& Controller)
{
	// The engine replaces PlayerState here and never calls PostLogin for returning connections.
	if (AArenaPlayerState* Previous = Controller ? Controller->GetPlayerState<AArenaPlayerState>() : nullptr)
	{
		Previous->SetPreserveTeamOnNextTravel(!Previous->IsOnlyASpectator() && !Previous->IsInactive());
	}

	Super::HandleSeamlessTravelPlayer(Controller);

	APlayerController* Player = Cast<APlayerController>(Controller);
	if (IsValid(Player) && !bLobbyClosed)
	{
		if (AArenaPlayerState* Member = Player->GetPlayerState<AArenaPlayerState>())
		{
			Member->ConsumePreservedLobbyTeam();
		}
		RegisterLobbyPlayer(Player, false);
	}
}

void AArenaLobbyGameMode::RegisterLobbyPlayer(APlayerController* NewPlayer, bool bAnnounceJoin)
{
	if (AArenaLobbyGameState* LobbyGameState = GetGameState<AArenaLobbyGameState>())
	{
		if (NewPlayer->IsLocalController() && NewPlayer->PlayerState && !bLobbyClosed)
		{
			LobbyGameState->SetHostPlayerState(NewPlayer->PlayerState);
		}
	}

	if (AArenaPlayerState* ArenaPlayerState = NewPlayer->GetPlayerState<AArenaPlayerState>())
	{
		if (ServerAssignTeamForPlayer(ArenaPlayerState))
		{
			if (bAnnounceJoin)
			{
				ArenaPlayerState->AnnounceRoomChatJoin();
			}
		}
		else if (!NewPlayer->IsLocalController())
		{
			RejectRemotePlayerController(NewPlayer, GetLobbyFullErrorMessage(), ENetCloseResult::JoinFailure);
		}
	}
}

void AArenaLobbyGameMode::Logout(AController* Exiting)
{
	if (APlayerController* ExitingPC = Cast<APlayerController>(Exiting))
	{
		PendingPostLoginControllers.Remove(ExitingPC);
	}

	bool bExitingPlayerWasHost = false;
	if (AArenaLobbyGameState* LobbyGameState = GetGameState<AArenaLobbyGameState>())
	{
		if (Exiting)
		{
			LobbyGameState->ReleaseSlot(Exiting->PlayerState);
		}
		if (Exiting && Exiting->PlayerState && LobbyGameState->GetHostPlayerState() == Exiting->PlayerState)
		{
			bExitingPlayerWasHost = true;
			LobbyGameState->SetHostPlayerState(nullptr);
		}
	}

	Super::Logout(Exiting);

	const UWorld* World = GetWorld();
	const bool bIsNormalMatchTravel = bStartGameRequested || (World && World->IsInSeamlessTravel());
	if (bExitingPlayerWasHost && HasAuthority() && !bLobbyClosed && !bIsNormalMatchTravel)
	{
		CloseLobbyOnHostDeparture(/*bMarkVoluntarilyLeaving=*/false);
	}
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
	return TryBeginCountdown(RequestingPlayer, false);
}

#if !UE_BUILD_SHIPPING
bool AArenaLobbyGameMode::TryStartSoloGame()
{
	UWorld* World = GetWorld();
	return World && TryBeginCountdown(World->GetFirstPlayerController(), true);
}
#endif

bool AArenaLobbyGameMode::IsRosterReady(const AArenaLobbyGameState& Lobby, bool bSolo) const
{
#if !UE_BUILD_SHIPPING
	if (bSolo)
	{
		const UWorld* World = GetWorld();
		const APlayerState* Host = Lobby.GetHostPlayerState();
		const APlayerController* Local = World->GetFirstPlayerController();
		const UNetDriver* Driver = World->GetNetDriver();
		return !World->bIsTearingDown && World->HasBegunPlay() && !Lobby.IsLobbyClosed()
			&& IsValid(Local) && Local->GetLocalPlayer() && Local->PlayerState == Host
			&& IsValid(Host) && !Host->IsInactive() && !Host->IsOnlyASpectator() && Lobby.HasLobbySlot(Host)
			&& Lobby.PlayerArray.Num() == 1 && Lobby.PlayerArray[0] == Host && World->GetNumPlayerControllers() == 1
			&& GetCurrentLobbyOccupancy() == 1 && (!Driver || Driver->ClientConnections.IsEmpty());
	}
#endif
	return Lobby.AreAllPlayersReady();
}

bool AArenaLobbyGameMode::TryBeginCountdown(const APlayerController* RequestingPlayer, bool bSolo)
{
	if (!HasAuthority() || bLobbyClosed || bStartGameRequested || !IsValid(RequestingPlayer) || !RequestingPlayer->HasAuthority())
	{
		return false;
	}

	AArenaLobbyGameState* LobbyState = GetGameState<AArenaLobbyGameState>();
	const APlayerState* Host = LobbyState ? LobbyState->GetHostPlayerState() : nullptr;
	if (!IsValid(Host) || RequestingPlayer->PlayerState != Host || !RequestingPlayer->IsLocalController())
	{
		UE_LOG(LogArena, Verbose, TEXT("AArenaLobbyGameMode::TryStartGame rejected non-host controller %s."), *GetNameSafe(RequestingPlayer));
		return false;
	}

	UWorld* World = GetWorld();
	if (!World || !World->NextURL.IsEmpty() || World->IsInSeamlessTravel()
		|| LobbyState->IsCountingDown() || !IsRosterReady(*LobbyState, bSolo))
	{
		return false;
	}

	// Keep the exception on this timer only. Cancellation and failed travel cannot enable another solo start.
	LobbyState->BeginCountdown(FTimerDelegate::CreateUObject(this, &ThisClass::FinishCountdown, bSolo));
	RejectPendingJoins();
	return true;
}

bool AArenaLobbyGameMode::IsAdmissionLocked() const
{
	const AArenaLobbyGameState* Lobby = GetGameState<AArenaLobbyGameState>();
	return bStartGameRequested || (Lobby && Lobby->IsCountingDown());
}

bool AArenaLobbyGameMode::TrySetLobbyReady(AArenaPlayerState* Player, bool bReady)
{
	AArenaLobbyGameState* Lobby = GetGameState<AArenaLobbyGameState>();
	const UWorld* World = GetWorld();
	if (!HasAuthority() || bLobbyClosed || IsAdmissionLocked() || !Lobby || !World
		|| !World->NextURL.IsEmpty() || World->IsInSeamlessTravel()
		|| !IsValid(Player) || Player->IsInactive() || Player->IsOnlyASpectator()
		|| !IsValid(Lobby->GetHostPlayerState()) || Player == Lobby->GetHostPlayerState()
		|| !Lobby->HasLobbySlot(Player) || !Lobby->PlayerArray.Contains(Player))
	{
		return false;
	}
	Lobby->SetPlayerReady(Player, bReady);
	return true;
}

void AArenaLobbyGameMode::FinishCountdown(bool bSolo)
{
	AArenaLobbyGameState* Lobby = GetGameState<AArenaLobbyGameState>();
	if (!HasAuthority() || !Lobby || !Lobby->IsCountingDown() || bStartGameRequested)
	{
		return;
	}

	UWorld* World = GetWorld();
	// Seats cannot change while counting down. Releasing any seat cancels the timer.
	if (!bLobbyClosed && World && World->NextURL.IsEmpty() && !World->IsInSeamlessTravel() && IsRosterReady(*Lobby, bSolo))
	{
		RejectPendingJoins();
		if (TryTravelToMatch(World))
		{
			return;
		}
	}
	Lobby->ClearCountdown();
	Lobby->ForceNetUpdate();
	Lobby->OnLobbyStateChanged.Broadcast();
}

bool AArenaLobbyGameMode::TryTravelToMatch(UWorld* World)
{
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

bool AArenaLobbyGameMode::TryCloseLobbyByHost(const APlayerController* RequestingPlayer, const TSoftObjectPtr<UWorld>& FrontEndMap)
{
	if (!HasAuthority() || bLobbyClosed || bStartGameRequested || !IsValid(RequestingPlayer) || !RequestingPlayer->HasAuthority())
	{
		return false;
	}

	const AArenaLobbyGameState* LobbyState = GetGameState<AArenaLobbyGameState>();
	const APlayerState* Host = LobbyState ? LobbyState->GetHostPlayerState() : nullptr;
	if (!IsValid(Host) || RequestingPlayer->PlayerState != Host || !RequestingPlayer->IsLocalController())
	{
		UE_LOG(LogArena, Verbose, TEXT("AArenaLobbyGameMode::TryCloseLobbyByHost rejected non-host controller %s."), *GetNameSafe(RequestingPlayer));
		return false;
	}

	UWorld* World = GetWorld();
	if (!World || World->IsInSeamlessTravel())
	{
		return false;
	}

	UE_LOG(LogArena, Log, TEXT("AArenaLobbyGameMode::TryCloseLobbyByHost closing lobby for host %s."), *GetNameSafe(RequestingPlayer));
	CloseLobbyOnHostDeparture(/*bMarkVoluntarilyLeaving=*/true);

#if WITH_DEV_AUTOMATION_TESTS
	if (HostCloseTravelOverrideForTesting)
	{
		HostCloseTravelOverrideForTesting(World, FrontEndMap);
		return true;
	}
#endif

	if (!FrontEndMap.IsNull())
	{
		UGameplayStatics::OpenLevelBySoftObjectPtr(World, FrontEndMap, true);
	}
	else if (UGameInstance* GameInstance = GetGameInstance())
	{
		GameInstance->ReturnToMainMenu();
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

	// Entering from the lobby always uses the full match flow, even in quick-play PIE.
	const bool bTravelAccepted = World->ServerTravel(TargetURL + TEXT("?FromLobby"), false, false);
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
	if (!HasAuthority() || bLobbyClosed || !LobbyState || !IsValid(Player) || !LobbyState->HasLobbySlot(Player)
		|| IsAdmissionLocked() || !World || !World->NextURL.IsEmpty() || World->IsInSeamlessTravel()
		|| (TeamId != 1 && TeamId != 2) || !LobbyTeamIds.Contains(static_cast<uint8>(TeamId)))
	{
		return EArenaLobbySeatResult::Rejected;
	}
	return LobbyState->TrySeatPlayer(Player, TeamId, SlotIndex);
}

int32 AArenaLobbyGameMode::GetCurrentLobbyOccupancy(const UNetConnection* ExcludingConnection) const
{
	const AArenaLobbyGameState* LobbyGameState = GetGameState<AArenaLobbyGameState>();
	const int32 GameModeCount = FMath::Max(0, NumPlayers + NumTravellingPlayers + NumSpectators);
	const int32 SeatedCount = LobbyGameState ? LobbyGameState->GetOccupiedSeatCount() : 0;

	int32 PendingPostLoginCount = 0;
	for (const TWeakObjectPtr<APlayerController>& WeakPC : PendingPostLoginControllers)
	{
		if (const APlayerController* PendingPC = WeakPC.Get())
		{
			if (!PendingPC->PlayerState || !PendingPC->PlayerState->IsInactive())
			{
				++PendingPostLoginCount;
			}
		}
	}

	int32 PendingWelcomedConnections = 0;
	const UWorld* World = GetWorld();
	if (const UNetDriver* NetDriver = World ? World->GetNetDriver() : nullptr)
	{
		for (const UNetConnection* Connection : NetDriver->ClientConnections)
		{
			if (IsValid(Connection)
				&& Connection != ExcludingConnection
				&& Connection->GetConnectionState() != USOCK_Closed
				&& Connection->ClientLoginState == EClientLoginState::Welcomed
				&& !IsValid(Connection->PlayerController))
			{
				++PendingWelcomedConnections;
			}
		}
	}

	return FMath::Max(GameModeCount, SeatedCount) + PendingPostLoginCount + PendingWelcomedConnections;
}

bool AArenaLobbyGameMode::IsLobbyAtCapacity(const UNetConnection* ExcludingConnection) const
{
	const AArenaLobbyGameState* LobbyGameState = GetGameState<AArenaLobbyGameState>();
	const int32 MaxCapacity = LobbyGameState ? LobbyGameState->GetMaxPlayerCount() : ResolveMaxPlayerCount();
	return GetCurrentLobbyOccupancy(ExcludingConnection) >= FMath::Max(2, MaxCapacity);
}

FString AArenaLobbyGameMode::GetLobbyFullErrorMessage()
{
	return TEXT("The lobby is full.");
}

FString AArenaLobbyGameMode::GetLobbyClosedErrorMessage()
{
	return TEXT("The host has left and the lobby has been closed.");
}

FString AArenaLobbyGameMode::GetLobbyStartingErrorMessage()
{
	return TEXT("LobbyMatchCountdownStarted");
}

FString AArenaLobbyGameMode::GetLobbySpectatorRejectedErrorMessage()
{
	return TEXT("Spectators are not allowed in the lobby.");
}

bool AArenaLobbyGameMode::ServerAssignTeamForPlayer(AArenaPlayerState* ArenaPlayerState)
{
	AArenaLobbyGameState* LobbyState = GetGameState<AArenaLobbyGameState>();
	if (!HasAuthority() || !LobbyState || !ArenaPlayerState)
	{
		return false;
	}

	if (ArenaPlayerState->IsOnlyASpectator())
	{
		LobbyState->ReleaseSlot(ArenaPlayerState);
		ArenaPlayerState->SetGenericTeamId(FGenericTeamId::NoTeam);
		return true;
	}

	if (LobbyState->HasLobbySlot(ArenaPlayerState))
	{
		return true;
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
		return false;
	}

	return true;
}

int32 AArenaLobbyGameMode::ResolveMaxPlayerCount() const
{
	return FMath::Clamp(MaxLobbyPlayers, 2, 2 * AArenaLobbyGameState::SlotsPerTeam);
}

void AArenaLobbyGameMode::CloseLobbyOnHostDeparture(bool bMarkVoluntarilyLeaving)
{
	if (!HasAuthority() || bLobbyClosed)
	{
		return;
	}

	bLobbyClosed = true;

	if (AArenaLobbyGameState* LobbyGameState = GetGameState<AArenaLobbyGameState>())
	{
		LobbyGameState->SetLobbyClosed(true);
		LobbyGameState->SetHostPlayerState(nullptr);
	}

	DisconnectRemoteClientsForLobbyClose();

	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		if (UCommonSessionSubsystem* SessionSubsystem = GameInstance->GetSubsystem<UCommonSessionSubsystem>())
		{
			if (bMarkVoluntarilyLeaving)
			{
				SessionSubsystem->MarkWorldVoluntarilyLeaving(GetWorld());
			}
			if (SessionSubsystem->HasActiveSession() || SessionSubsystem->IsSessionBusy())
			{
				SessionSubsystem->CloseAndCleanUpHostedSession();
			}
		}
	}
}

void AArenaLobbyGameMode::DisconnectRemoteClientsForLobbyClose() const
{
	const UWorld* World = GetWorld();
	UNetDriver* NetDriver = World ? World->GetNetDriver() : nullptr;
	if (!NetDriver)
	{
		return;
	}

	// Copy the connection array because closing a connection can mutate ClientConnections.
	TArray<TObjectPtr<UNetConnection>> RemoteConnections = NetDriver->ClientConnections;
	for (UNetConnection* Connection : RemoteConnections)
	{
		if (IsValid(Connection))
		{
			RejectConnection(Connection, GetLobbyClosedErrorMessage(), ENetCloseResult::HostClosedConnection);
		}
	}
}

void AArenaLobbyGameMode::RejectPendingJoins()
{
	// Login may already have created a controller without admitting it to a seat.
	const TArray<TWeakObjectPtr<APlayerController>> Pending = PendingPostLoginControllers.Array();
	for (const TWeakObjectPtr<APlayerController>& Controller : Pending)
	{
		RejectRemotePlayerController(Controller.Get(), GetLobbyStartingErrorMessage(), ENetCloseResult::JoinFailure);
	}

	// A Welcomed client has passed PreLogin but can finish loading after the server travels.
	const UWorld* World = GetWorld();
	const UNetDriver* Driver = World ? World->GetNetDriver() : nullptr;
	if (Driver)
	{
		const TArray<TObjectPtr<UNetConnection>> Connections = Driver->ClientConnections;
		for (UNetConnection* Connection : Connections)
		{
			if (IsValid(Connection) && Connection->ClientLoginState == EClientLoginState::Welcomed
				&& !IsValid(Connection->PlayerController))
			{
				RejectConnection(Connection, GetLobbyStartingErrorMessage(), ENetCloseResult::JoinFailure);
			}
		}
	}
}

void AArenaLobbyGameMode::RejectRemotePlayerController(APlayerController* RemotePlayer, const FString& FailureMessage,
	ENetCloseResult CloseResult) const
{
	if (!IsValid(RemotePlayer) || RemotePlayer->IsLocalController())
	{
		return;
	}

	if (UNetConnection* Connection = Cast<UNetConnection>(RemotePlayer->Player))
	{
		RejectConnection(Connection, FailureMessage, CloseResult);
	}

	RemotePlayer->Destroy();
}

void AArenaLobbyGameMode::RejectConnection(UNetConnection* Connection, const FString& FailureMessage, ENetCloseResult CloseResult) const
{
	if (Connection->GetConnectionState() == USOCK_Closed)
	{
		return;
	}
	if (Connection->Channels.IsValidIndex(0) && Connection->Channels[0])
	{
		FString FailureCopy = FailureMessage;
		Connection->SendCloseReason(CloseResult);
		FNetControlMessage<NMT_Failure>::Send(Connection, FailureCopy);
		Connection->FlushNet(true);
		Connection->Close(CloseResult);
	}
	else
	{
		Connection->SetConnectionState(USOCK_Closed);
	}
}
