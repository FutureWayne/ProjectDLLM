// Copyright Ludens Studio. All Rights Reserved.

#include "ArenaLogChannels.h"
#include "Engine/Engine.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameMode/ArenaLobbyGameMode.h"
#include "GameState/ArenaLobbyGameState.h"
#include "HAL/IConsoleManager.h"
#include "Player/ArenaPlayerState.h"

namespace ArenaLobbyDebug
{
	const FName VirtualHostTag(TEXT("Arena.Lobby.PIE.VirtualHost"));

	UWorld* ResolvePlayWorld(UWorld* World)
	{
		if (!GEngine || (World && World->WorldType != EWorldType::Editor))
		{
			return World;
		}

		// The editor console may pass the editor world. Never guess between multiple play instances.
		UWorld* PlayWorld = nullptr;
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::PIE && IsValid(Context.World()))
			{
				if (PlayWorld)
				{
					return nullptr;
				}
				PlayWorld = Context.World();
			}
		}
		return PlayWorld;
	}

	void RestoreHost(AArenaLobbyGameState* Lobby, APlayerState* Local, APlayerState* VirtualHost)
	{
		FGameModeEvents::OnGameModePreLoginEvent().RemoveAll(VirtualHost);
		Lobby->SetHostPlayerState(Local);
		VirtualHost->Destroy();
		UE_LOG(LogArena, Display, TEXT("Arena.UI.Lobby.Guest restored the local host."));
	}

	void ToggleGuest(UWorld* InWorld)
	{
		UWorld* World = ResolvePlayWorld(InWorld);
		if (!IsValid(World) || World->WorldType != EWorldType::PIE || World->bIsTearingDown || !World->HasBegunPlay()
			|| (World->GetNetMode() != NM_Standalone && World->GetNetMode() != NM_ListenServer))
		{
			UE_LOG(LogArena, Display, TEXT("Arena.UI.Lobby.Guest requires a local PIE host."));
			return;
		}

		const AArenaLobbyGameMode* Mode = World->GetAuthGameMode<AArenaLobbyGameMode>();
		AArenaLobbyGameState* Lobby = World->GetGameState<AArenaLobbyGameState>();
		APlayerController* Controller = World->GetFirstPlayerController();
		AArenaPlayerState* Local = Controller ? Controller->GetPlayerState<AArenaPlayerState>() : nullptr;
		if (!Mode || !Lobby || !Lobby->HasAuthority() || Lobby->IsLobbyClosed() || Lobby->IsCountingDown()
			|| Mode->IsStartGameRequested() || !World->NextURL.IsEmpty() || World->IsInSeamlessTravel()
			|| !IsValid(Local) || !Controller->GetLocalPlayer() || !Lobby->HasLobbySlot(Local))
		{
			UE_LOG(LogArena, Display, TEXT("Arena.UI.Lobby.Guest requires an open lobby with a seated local player."));
			return;
		}

		APlayerState* Host = Lobby->GetHostPlayerState();
		if (IsValid(Host) && Host->ActorHasTag(VirtualHostTag) && !Host->GetOwner())
		{
			RestoreHost(Lobby, Local, Host);
			return;
		}

		// Host Game travels to Lobby?listen even when PIE started in standalone mode.
		const UNetDriver* Driver = World->GetNetDriver();
		if (Host != Local || Lobby->PlayerArray.Num() != 1 || World->GetNumPlayerControllers() != 1
			|| (Driver && !Driver->ClientConnections.IsEmpty()))
		{
			UE_LOG(LogArena, Display, TEXT("Arena.UI.Lobby.Guest requires a solo host with no connected or joining clients."));
			return;
		}

		// Keep the local controller and its RPC ownership intact. Only the temporary host needs a new seat.
		AArenaPlayerState* VirtualHost = World->SpawnActor<AArenaPlayerState>();
		if (!VirtualHost)
		{
			UE_LOG(LogArena, Warning, TEXT("Arena.UI.Lobby.Guest could not spawn a temporary host."));
			return;
		}
		VirtualHost->SetReplicates(false);
		VirtualHost->Tags.Add(VirtualHostTag);
		VirtualHost->SetPlayerName(TEXT("Nova-01"));
		VirtualHost->SetPlayerId(Local->GetPlayerId() == 1 ? 2 : 1);
		const int32 OtherTeam = Local->GetTeamId() == 1 ? 2 : 1;
		if (Lobby->TrySeatPlayer(VirtualHost, OtherTeam, 0) != EArenaLobbySeatResult::Seated)
		{
			VirtualHost->Destroy();
			UE_LOG(LogArena, Warning, TEXT("Arena.UI.Lobby.Guest could not seat the temporary host."));
			return;
		}

		if (World->GetNetMode() == NM_ListenServer)
		{
			// Restore before a joining client can receive the roster or be assigned a seat.
			FGameModeEvents::OnGameModePreLoginEvent().AddWeakLambda(VirtualHost,
				[VirtualHost, WeakLocal = TWeakObjectPtr<AArenaPlayerState>(Local)](
					AGameModeBase* JoiningMode, const FUniqueNetIdRepl&, FString& ErrorMessage)
				{
					if (!ErrorMessage.IsEmpty() || !JoiningMode || JoiningMode->GetWorld() != VirtualHost->GetWorld())
					{
						return;
					}
					AArenaLobbyGameState* State = JoiningMode->GetGameState<AArenaLobbyGameState>();
					AArenaPlayerState* Player = WeakLocal.Get();
					if (State && State->GetHostPlayerState() == VirtualHost && Player && State->HasLobbySlot(Player))
					{
						RestoreHost(State, Player, VirtualHost);
					}
				});
		}
		Lobby->SetHostPlayerState(VirtualHost);
		UE_LOG(LogArena, Display, TEXT("Local player is now a guest. Run Arena.UI.Lobby.Guest again to restore the host."));
	}

	FAutoConsoleCommandWithWorld GuestCommand(
		TEXT("Arena.UI.Lobby.Guest"),
		TEXT("Toggle the local player between host and guest in a solo PIE lobby, including Host Game."),
		FConsoleCommandWithWorldDelegate::CreateStatic(&ToggleGuest),
		ECVF_Cheat);
}
