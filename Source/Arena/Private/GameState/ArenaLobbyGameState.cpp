// Copyright Ludens Studio. All Rights Reserved.

#include "GameState/ArenaLobbyGameState.h"

#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "Player/ArenaPlayerState.h"
#include "Teams/ArenaTeamAgentInterface.h"

AArenaLobbyGameState::AArenaLobbyGameState(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

void AArenaLobbyGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(ThisClass, HostPlayerState);
	DOREPLIFETIME(ThisClass, MaxPlayerCount);
	DOREPLIFETIME(ThisClass, Seats);
	DOREPLIFETIME(ThisClass, bLobbyClosed);
	DOREPLIFETIME(ThisClass, ReadyPlayers);
	DOREPLIFETIME(ThisClass, CountdownGeneration);
	DOREPLIFETIME(ThisClass, CountdownEndServerTime);
}

void AArenaLobbyGameState::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	OnLobbyStateChanged.Clear();
	ClearCountdown();

	Super::EndPlay(EndPlayReason);
}

void AArenaLobbyGameState::AddPlayerState(APlayerState* PlayerState)
{
	Super::AddPlayerState(PlayerState);

	OnLobbyStateChanged.Broadcast();
}

void AArenaLobbyGameState::RemovePlayerState(APlayerState* PlayerState)
{
	Super::RemovePlayerState(PlayerState);

	if (HasAuthority() && HasLobbySlot(PlayerState))
	{
		ReleaseSlot(PlayerState);
		return;
	}
	OnLobbyStateChanged.Broadcast();
}

int32 AArenaLobbyGameState::GetSeatIndex(int32 TeamId, int32 SlotIndex) const
{
	if ((TeamId != 1 && TeamId != 2) || SlotIndex < 0 || SlotIndex >= SlotsPerTeam || SlotIndex >= MaxPlayerCount / 2)
	{
		return INDEX_NONE;
	}
	return (TeamId - 1) * SlotsPerTeam + SlotIndex;
}

APlayerState* AArenaLobbyGameState::GetSlotOccupant(int32 TeamId, int32 SlotIndex) const
{
	const int32 Index = GetSeatIndex(TeamId, SlotIndex);
	return Seats.IsValidIndex(Index) ? Seats[Index].Get() : nullptr;
}

int32 AArenaLobbyGameState::GetOccupiedSeatCount() const
{
	int32 Count = 0;
	const int32 MaxSeatCount = FMath::Min(Seats.Num(), 2 * SlotsPerTeam);
	for (int32 Index = 0; Index < MaxSeatCount; ++Index)
	{
		if (const APlayerState* Occupant = Seats[Index].Get(); IsValid(Occupant) && !Occupant->IsInactive())
		{
			++Count;
		}
	}
	return Count;
}

bool AArenaLobbyGameState::HasLobbySlot(const APlayerState* Player) const
{
	return Player && Seats.Contains(Player);
}

EArenaLobbySeatResult AArenaLobbyGameState::TrySeatPlayer(AArenaPlayerState* Player, int32 TeamId, int32 SlotIndex)
{
	const int32 Target = GetSeatIndex(TeamId, SlotIndex);
	if (!HasAuthority() || bLobbyClosed || IsCountingDown() || Target == INDEX_NONE || !IsValid(Player) || Player->IsInactive()
		|| Player->IsOnlyASpectator() || !PlayerArray.Contains(Player) || IsPlayerReady(Player))
	{
		return EArenaLobbySeatResult::Rejected;
	}
	if (const APlayerState* Occupant = GetSlotOccupant(TeamId, SlotIndex))
	{
		return Occupant == Player ? EArenaLobbySeatResult::Rejected : EArenaLobbySeatResult::Taken;
	}

	// Validate the destination before releasing anything. Team change listeners
	// may synchronously read the seating chart, so update both entries first.
	Seats.SetNum(2 * SlotsPerTeam);
	const int32 Previous = Seats.IndexOfByKey(Player);
	if (Previous != INDEX_NONE)
	{
		Seats[Previous] = nullptr;
	}
	Seats[Target] = Player;
	Player->bHasRoomChatSlot = true;
	Player->SetGenericTeamId(IntegerToGenericTeamId(TeamId));
	ForceNetUpdate();
	OnLobbyStateChanged.Broadcast();
	return EArenaLobbySeatResult::Seated;
}

void AArenaLobbyGameState::ReleaseSlot(APlayerState* Player)
{
	if (!HasAuthority() || !Player)
	{
		return;
	}
	const int32 Index = Seats.IndexOfByKey(Player);
	if (Index != INDEX_NONE)
	{
		Seats[Index] = nullptr;
		if (AArenaPlayerState* Member = Cast<AArenaPlayerState>(Player))
		{
			Member->bHasRoomChatSlot = false;
		}
		ReadyPlayers.Remove(Player);
		ClearCountdown();
		ForceNetUpdate();
		OnLobbyStateChanged.Broadcast();
	}
}

bool AArenaLobbyGameState::IsPlayerReady(const APlayerState* Player) const
{
	return IsValid(Player) && Player != HostPlayerState && ReadyPlayers.Contains(Player);
}

bool AArenaLobbyGameState::AreAllPlayersReady() const
{
	if (bLobbyClosed || !IsValid(HostPlayerState) || !HasLobbySlot(HostPlayerState))
	{
		return false;
	}

	bool bHasGuest = false;
	for (const APlayerState* Player : Seats)
	{
		if (!Player)
		{
			continue;
		}
		if (!IsValid(Player) || Player->IsInactive() || Player->IsOnlyASpectator() || !PlayerArray.Contains(Player))
		{
			return false;
		}
		if (Player != HostPlayerState)
		{
			if (!IsPlayerReady(Player))
			{
				return false;
			}
			bHasGuest = true;
		}
	}
	return bHasGuest;
}

void AArenaLobbyGameState::SetPlayerReady(APlayerState* Player, bool bReady)
{
	if (!HasAuthority() || IsPlayerReady(Player) == bReady)
	{
		return;
	}
	if (bReady)
	{
		ReadyPlayers.AddUnique(Player);
	}
	else
	{
		ReadyPlayers.Remove(Player);
	}
	ForceNetUpdate();
	OnLobbyStateChanged.Broadcast();
}

int32 AArenaLobbyGameState::GetCountdownSecondsRemaining() const
{
	if (!IsCountingDown())
	{
		return 0;
	}
	return FMath::Clamp(FMath::CeilToInt32(CountdownEndServerTime - GetServerWorldTimeSeconds()), 0, CountdownDurationSeconds);
}

void AArenaLobbyGameState::BeginCountdown(const FTimerDelegate& OnElapsed)
{
	++CountdownGeneration;
	CountdownEndServerTime = GetServerWorldTimeSeconds() + CountdownDurationSeconds;
	GetWorldTimerManager().SetTimer(CountdownTimer, OnElapsed, CountdownDurationSeconds, false);
	ForceNetUpdate();
	OnLobbyStateChanged.Broadcast();
}

void AArenaLobbyGameState::ClearCountdown()
{
	if (IsCountingDown())
	{
		GetWorldTimerManager().ClearTimer(CountdownTimer);
		CountdownEndServerTime = 0.0;
		++CountdownGeneration;
	}
}

void AArenaLobbyGameState::OnRep_StartState()
{
	OnLobbyStateChanged.Broadcast();
}

void AArenaLobbyGameState::OnRep_Seats()
{
	OnLobbyStateChanged.Broadcast();
}

void AArenaLobbyGameState::SetHostPlayerState(APlayerState* InHostPlayerState)
{
	if (!HasAuthority())
	{
		return;
	}

	if (HostPlayerState == InHostPlayerState)
	{
		return;
	}

	HostPlayerState = InHostPlayerState;
	ReadyPlayers.Remove(InHostPlayerState);
	ClearCountdown();
	ForceNetUpdate();
	OnLobbyStateChanged.Broadcast();
}

void AArenaLobbyGameState::SetMaxPlayerCount(int32 InMaxPlayerCount)
{
	if (!HasAuthority())
	{
		return;
	}

	const int32 ClampedMax = FMath::Clamp(InMaxPlayerCount, 2, 2 * SlotsPerTeam);
	if (MaxPlayerCount == ClampedMax)
	{
		return;
	}

	MaxPlayerCount = ClampedMax;
	ForceNetUpdate();
	OnLobbyStateChanged.Broadcast();
}

void AArenaLobbyGameState::SetLobbyClosed(bool bInLobbyClosed)
{
	if (!HasAuthority())
	{
		return;
	}

	if (bLobbyClosed == bInLobbyClosed)
	{
		return;
	}

	bLobbyClosed = bInLobbyClosed;
	if (bLobbyClosed)
	{
		ClearCountdown();
	}
	ForceNetUpdate();
	OnLobbyStateChanged.Broadcast();
}

void AArenaLobbyGameState::OnRep_HostPlayerState()
{
	OnLobbyStateChanged.Broadcast();
}

void AArenaLobbyGameState::OnRep_MaxPlayerCount()
{
	OnLobbyStateChanged.Broadcast();
}

void AArenaLobbyGameState::OnRep_LobbyClosed()
{
	OnLobbyStateChanged.Broadcast();
}
