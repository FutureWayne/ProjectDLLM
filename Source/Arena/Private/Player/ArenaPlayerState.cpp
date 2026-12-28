// Fill out your copyright notice in the Description page of Project Settings.


#include "Player/ArenaPlayerState.h"

#include "AbilitySystem/ArenaAbilitySet.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/ArenaCombatSet.h"
#include "AbilitySystem/ArenaHealthSet.h"
#include "Character/DEPRECATED_ABlasterCharacter.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameMode/ArenaLobbyGameMode.h"
#include "GameState/ArenaLobbyGameState.h"
#include "Messages/ArenaVerbMessage.h"
#include "Net/UnrealNetwork.h"
#include "Player/ArenaPlayerController.h"
#include "Player/ArenaProgressionComponent.h"

AArenaPlayerState::AArenaPlayerState()
{
	Progression = CreateOptionalDefaultSubobject<UArenaProgressionComponent>(TEXT("Progression"));
	AbilitySystemComponent = CreateDefaultSubobject<UArenaAbilitySystemComponent>(TEXT("AbilitySystemComponent"));
	AbilitySystemComponent->SetIsReplicated(true);
	AbilitySystemComponent->SetReplicationMode(EGameplayEffectReplicationMode::Mixed);

	ArenaHealthSet = CreateDefaultSubobject<UArenaHealthSet>(TEXT("HealthSet"));
	ArenaCombatSet = CreateDefaultSubobject<UArenaCombatSet>(TEXT("CombatSet"));
	
	SetNetUpdateFrequency(100.0f);
}

void AArenaPlayerState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	DOREPLIFETIME(AArenaPlayerState, MyTeamID);
	DOREPLIFETIME(AArenaPlayerState, StatTags);
}

void AArenaPlayerState::RequestLobbySlot(int32 TeamId, int32 SlotIndex, FSimpleDelegate OnSlotTaken)
{
	if (const AArenaLobbyGameState* Lobby = GetWorld()->GetGameState<AArenaLobbyGameState>())
	{
		LobbySlotTakenCallback = MoveTemp(OnSlotTaken);
		ServerRequestLobbySlot(TeamId, SlotIndex, ++LobbySlotRequestId, Lobby->GetCountdownGeneration());
	}
}

void AArenaPlayerState::RequestLobbyReady(bool bReady)
{
	if (const AArenaLobbyGameState* Lobby = GetWorld()->GetGameState<AArenaLobbyGameState>())
	{
		ServerRequestLobbyReady(bReady, Lobby->GetCountdownGeneration());
	}
}

void AArenaPlayerState::ServerRequestLobbyReady_Implementation(bool bReady, uint32 CountdownGeneration)
{
	const APlayerController* Controller = GetPlayerController();
	const AArenaLobbyGameState* State = GetWorld()->GetGameState<AArenaLobbyGameState>();
	if (!IsValid(Controller) || Controller->PlayerState != this || !State || CountdownGeneration != State->GetCountdownGeneration())
	{
		return;
	}
	if (AArenaLobbyGameMode* Lobby = GetWorld()->GetAuthGameMode<AArenaLobbyGameMode>())
	{
		Lobby->TrySetLobbyReady(this, bReady);
	}
}

void AArenaPlayerState::ClearLobbySlotCallback(const UObject* Listener)
{
	if (LobbySlotTakenCallback.IsBoundToObject(Listener))
	{
		LobbySlotTakenCallback.Unbind();
	}
}

void AArenaPlayerState::ServerRequestLobbySlot_Implementation(int32 TeamId, int32 SlotIndex, uint32 RequestId, uint32 CountdownGeneration)
{
	const APlayerController* Controller = GetPlayerController();
	const AArenaLobbyGameState* State = GetWorld()->GetGameState<AArenaLobbyGameState>();
	if (!IsValid(Controller) || Controller->PlayerState != this || !State || CountdownGeneration != State->GetCountdownGeneration())
	{
		return;
	}
	if (AArenaLobbyGameMode* Lobby = GetWorld()->GetAuthGameMode<AArenaLobbyGameMode>())
	{
		if (Lobby->TryMoveToLobbySlot(this, TeamId, SlotIndex) == EArenaLobbySeatResult::Taken)
		{
			ClientLobbySlotTaken(RequestId);
		}
	}
}

void AArenaPlayerState::ClientLobbySlotTaken_Implementation(uint32 RequestId)
{
	if (RequestId == LobbySlotRequestId)
	{
		FSimpleDelegate Callback = MoveTemp(LobbySlotTakenCallback);
		Callback.ExecuteIfBound();
	}
}

void AArenaPlayerState::CopyProperties(APlayerState* PlayerState)
{
	Super::CopyProperties(PlayerState);

	if (AArenaPlayerState* TargetPlayerState = Cast<AArenaPlayerState>(PlayerState))
	{
		if (bPreserveTeamOnNextTravel && MyTeamID != FGenericTeamId::NoTeam && TargetPlayerState->HasAuthority())
		{
			TargetPlayerState->SetGenericTeamId(MyTeamID);
			TargetPlayerState->bHasPreservedLobbyTeam = true;
		}
	}

	bPreserveTeamOnNextTravel = false;
}

void AArenaPlayerState::SetPreserveTeamOnNextTravel(bool bInPreserve)
{
	if (HasAuthority())
	{
		bPreserveTeamOnNextTravel = bInPreserve;
	}
}

bool AArenaPlayerState::IsPendingLobbyTeamPreservation() const
{
	return HasAuthority() && bPreserveTeamOnNextTravel;
}

bool AArenaPlayerState::ConsumePreservedLobbyTeam()
{
	if (!HasAuthority())
	{
		return false;
	}

	const bool bPreserved = bHasPreservedLobbyTeam;
	bHasPreservedLobbyTeam = false;
	return bPreserved;
}

UAbilitySystemComponent* AArenaPlayerState::GetAbilitySystemComponent() const
{
	return AbilitySystemComponent;
}

AArenaPlayerController* AArenaPlayerState::GetArenaPlayerController() const
{
	return Cast<AArenaPlayerController>(GetOwner());
}

UArenaProgressionComponent* AArenaPlayerState::GetProgression() const
{
	return IsValid(Progression) ? Progression.Get() : nullptr;
}

void AArenaPlayerState::AddAbilitySet(const UArenaAbilitySet* AbilitySet)
{
	if (!AbilitySystemComponent)
	{
		return;
	}

	// Remove any existing abilities
	AbilitySetHandles.RemoveAbilitiesFromAbilitySystem(AbilitySystemComponent);
	AbilitySet->GiveToAbilitySystem(AbilitySystemComponent, &AbilitySetHandles);
}


void AArenaPlayerState::SetGenericTeamId(const FGenericTeamId& NewTeamID)
{
	if (HasAuthority())
	{
		const FGenericTeamId OldTeamID = MyTeamID;

		MARK_PROPERTY_DIRTY_FROM_NAME(ThisClass, MyTeamID, this);
		MyTeamID = NewTeamID;
		ConditionalBroadcastTeamChanged(this, OldTeamID, NewTeamID);
	}
	else
	{
		UE_LOG(LogTemp, Error, TEXT("Cannot set team for %s on non-authority"), *GetPathName(this));
	}
}

FGenericTeamId AArenaPlayerState::GetGenericTeamId() const
{
	return MyTeamID;
}

FOnArenaTeamIndexChangedDelegate* AArenaPlayerState::GetOnTeamIndexChangedDelegate()
{
	return &OnTeamChangedDelegate;
}

void AArenaPlayerState::AddStatTagStack(FGameplayTag Tag, int32 StackCount)
{
	StatTags.AddStack(Tag, StackCount);
}

void AArenaPlayerState::RemoveStatTagStack(FGameplayTag Tag, int32 StackCount)
{
	StatTags.RemoveStack(Tag, StackCount);
}

int32 AArenaPlayerState::GetStatTagStackCount(FGameplayTag Tag) const
{
	return StatTags.GetStackCount(Tag);
}

bool AArenaPlayerState::HasStatTag(FGameplayTag Tag) const
{
	return StatTags.ContainsTag(Tag);
}

void AArenaPlayerState::ClientBroadcastMessage_Implementation(const FArenaVerbMessage Message)
{
	// This check is needed to prevent running the action when in standalone mode
	if (GetNetMode() == NM_Client)
	{
		UGameplayMessageSubsystem::Get(this).BroadcastMessage(Message.Verb, Message);
	}
}

void AArenaPlayerState::OnRep_MyTeamID(FGenericTeamId OldTeamID)
{
	ConditionalBroadcastTeamChanged(this, OldTeamID, MyTeamID);
}
