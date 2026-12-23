// Copyright Ludens Studio. All Rights Reserved.

#include "System/ArenaLobbySessionSubsystem.h"

#include "CommonSessionSubsystem.h"
#include "CommonUserTypes.h"
#include "Engine/EngineBaseTypes.h"
#include "Engine/GameInstance.h"
#include "Engine/NetDriver.h"
#include "Engine/World.h"
#include "GameMode/ArenaLobbyGameMode.h"
#include "GameState/ArenaLobbyGameState.h"

#define LOCTEXT_NAMESPACE "ArenaLobbySession"

namespace ArenaLobbySession
{
	bool MatchesLobbyFullReason(const FString& RawReason)
	{
		return RawReason.Contains(AArenaLobbyGameMode::GetLobbyFullErrorMessage(), ESearchCase::IgnoreCase)
			|| RawReason.Contains(TEXT("lobby is full"), ESearchCase::IgnoreCase)
			|| RawReason.Contains(TEXT("server full"), ESearchCase::IgnoreCase)
			|| RawReason.Contains(TEXT("game is full"), ESearchCase::IgnoreCase);
	}

	bool MatchesLobbyClosedReason(const FString& RawReason)
	{
		return RawReason.Contains(AArenaLobbyGameMode::GetLobbyClosedErrorMessage(), ESearchCase::IgnoreCase)
			|| RawReason.Contains(TEXT("host has left"), ESearchCase::IgnoreCase)
			|| RawReason.Contains(TEXT("lobby has been closed"), ESearchCase::IgnoreCase)
			|| RawReason.Contains(TEXT("lobby is closed"), ESearchCase::IgnoreCase);
	}
}

void UArenaLobbySessionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	Collection.InitializeDependency<UCommonSessionSubsystem>();
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UCommonSessionSubsystem* SessionSubsystem = GameInstance->GetSubsystem<UCommonSessionSubsystem>())
		{
			SessionSubsystem->OnTranslateNetworkFailure.BindUObject(this, &ThisClass::HandleTranslateNetworkFailure);
		}
	}
}

void UArenaLobbySessionSubsystem::Deinitialize()
{
	if (UGameInstance* GameInstance = GetGameInstance())
	{
		if (UCommonSessionSubsystem* SessionSubsystem = GameInstance->GetSubsystem<UCommonSessionSubsystem>())
		{
			if (SessionSubsystem->OnTranslateNetworkFailure.IsBoundToObject(this))
			{
				SessionSubsystem->OnTranslateNetworkFailure.Unbind();
			}
		}
	}

	Super::Deinitialize();
}

void UArenaLobbySessionSubsystem::ClassifyLobbyNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType,
	const FString& RawReason, FOnlineResultInformation& InOutResult)
{
	if (RawReason.Contains(AArenaLobbyGameMode::GetLobbyStartingErrorMessage(), ESearchCase::IgnoreCase))
	{
		InOutResult.ErrorId = TEXT("LobbyStarting");
		InOutResult.ErrorText = LOCTEXT("LobbyStartingErrorBody", "The match countdown has started. You can't join this lobby right now.");
		return;
	}

	if (ArenaLobbySession::MatchesLobbyFullReason(RawReason))
	{
		InOutResult.ErrorId = TEXT("LobbyFull");
		InOutResult.ErrorText = LOCTEXT("LobbyFullErrorBody", "The lobby is full (6/6). Please try again when a slot opens.");
		return;
	}

	if (ArenaLobbySession::MatchesLobbyClosedReason(RawReason))
	{
		InOutResult.ErrorId = TEXT("LobbyClosed");
		InOutResult.ErrorText = LOCTEXT("LobbyClosedErrorBody", "The host has left and the lobby has been closed.");
		return;
	}

	const bool bIsClientInLobby = World != nullptr
		&& World->GetGameState<AArenaLobbyGameState>() != nullptr
		&& !World->IsInSeamlessTravel()
		&& (World->GetNetMode() == NM_Client || (NetDriver != nullptr && NetDriver->GetNetMode() == NM_Client));

	const bool bIsHostDisconnectFailure = FailureType == ENetworkFailure::ConnectionLost
		|| FailureType == ENetworkFailure::ConnectionTimeout
		|| FailureType == ENetworkFailure::FailureReceived;

	if (bIsClientInLobby && bIsHostDisconnectFailure)
	{
		InOutResult.ErrorId = TEXT("LobbyClosed");
		InOutResult.ErrorText = LOCTEXT("LobbyClosedErrorBody", "The host has left and the lobby has been closed.");
	}
}

void UArenaLobbySessionSubsystem::HandleTranslateNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType,
	const FString& RawReason, FOnlineResultInformation& InOutResult)
{
	ClassifyLobbyNetworkFailure(World, NetDriver, FailureType, RawReason, InOutResult);
}

#undef LOCTEXT_NAMESPACE
