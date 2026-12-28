// Fill out your copyright notice in the Description page of Project Settings.


#include "Player/ArenaPlayerState.h"

#include "AbilitySystem/ArenaAbilitySet.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/ArenaCombatSet.h"
#include "AbilitySystem/ArenaHealthSet.h"
#include "Character/DEPRECATED_ABlasterCharacter.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "GameMode/ArenaLobbyGameMode.h"
#include "GameState/ArenaGameState.h"
#include "GameState/ArenaLobbyGameState.h"
#include "Messages/ArenaVerbMessage.h"
#include "Net/UnrealNetwork.h"
#include "Player/ArenaPlayerController.h"
#include "Player/ArenaProgressionComponent.h"
#include "System/ArenaRoomChatSubsystem.h"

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
	DOREPLIFETIME_CONDITION(AArenaPlayerState, bHasRoomChatSlot, COND_OwnerOnly);
}

void AArenaPlayerState::SeamlessTravelTo(APlayerState* NewPlayerState)
{
	Super::SeamlessTravelTo(NewPlayerState);

	// Do not copy membership to inactive states kept by GameMode after a disconnect.
	if (AArenaPlayerState* Next = Cast<AArenaPlayerState>(NewPlayerState))
	{
		Next->bHasRoomChatSlot = bHasRoomChatSlot;
		Next->RoomChatRules = RoomChatRules;
		bHasRoomChatSlot = false;
	}
}

bool AArenaPlayerState::CanUseRoomChat() const
{
	const UWorld* World = GetWorld();
	APlayerController* Controller = GetPlayerController();
	if (!World || World->bIsTearingDown || World->IsInSeamlessTravel() || !World->NextURL.IsEmpty()
		|| !IsValid(Controller) || Controller->PlayerState != this || !Controller->Player
		|| IsInactive() || IsOnlyASpectator() || IsABot() || !bHasRoomChatSlot)
	{
		return false;
	}

	const AGameStateBase* State = World->GetGameState();
	if (!State || !State->PlayerArray.Contains(this) || (HasAuthority() && !Controller->HasClientLoadedCurrentWorld()))
	{
		return false;
	}
	if (const AArenaLobbyGameState* Lobby = Cast<AArenaLobbyGameState>(State))
	{
		return !Lobby->IsLobbyClosed() && Lobby->HasLobbySlot(this);
	}
	return State->IsA<AArenaGameState>();
}

void AArenaPlayerState::ServerSendRoomChat_Implementation(const FString& Body)
{
	if (!CanUseRoomChat())
	{
		return;
	}

	FArenaRoomChatMessage Message;
	Message.Body = Body;
	const EArenaRoomChatResult Result = RoomChatRules.Accept(Message.Body, FPlatformTime::Seconds());
	if (Result != EArenaRoomChatResult::Accepted)
	{
		ClientRoomChatRejected(Result);
		return;
	}

	BroadcastRoomChat(MoveTemp(Message));
}

void AArenaPlayerState::AnnounceRoomChatJoin()
{
	if (HasAuthority() && CanUseRoomChat())
	{
		FArenaRoomChatMessage Message;
		Message.Type = EArenaRoomChatMessageType::PlayerJoined;
		BroadcastRoomChat(MoveTemp(Message));
	}
}

void AArenaPlayerState::BroadcastRoomChat(FArenaRoomChatMessage Message)
{
	Message.SenderId = GetPlayerId();
	Message.TeamId = GetTeamId();
	Message.SenderName = GetPlayerName();

	// Route once through each recipient's owning connection, including the listen host.
	for (APlayerState* Player : GetWorld()->GetGameState()->PlayerArray)
	{
		AArenaPlayerState* Recipient = Cast<AArenaPlayerState>(Player);
		if (IsValid(Recipient) && Recipient->CanUseRoomChat())
		{
			Recipient->ClientReceiveRoomChat(Message);
		}
	}
}

UArenaRoomChatSubsystem* AArenaPlayerState::GetLocalChat() const
{
	const APlayerController* Controller = GetPlayerController();
	if (IsValid(Controller) && Controller->PlayerState == this)
	{
		return ULocalPlayer::GetSubsystem<UArenaRoomChatSubsystem>(Controller->GetLocalPlayer());
	}
	return nullptr;
}

void AArenaPlayerState::ClientInitialize(AController* C)
{
	Super::ClientInitialize(C);

	if (UArenaRoomChatSubsystem* Chat = GetLocalChat())
	{
		for (const FArenaRoomChatMessage& Message : PendingRoomChat)
		{
			Chat->Receive(Message);
		}
		PendingRoomChat.Empty();
	}
}

void AArenaPlayerState::ClientReceiveRoomChat_Implementation(const FArenaRoomChatMessage& Message)
{
	if (UArenaRoomChatSubsystem* Chat = GetLocalChat())
	{
		Chat->Receive(Message);
	}
	else if (!HasAuthority())
	{
		// The initial reliable RPC can precede the controller's replicated PlayerState reference.
		if (PendingRoomChat.Num() == UArenaRoomChatSubsystem::MaxHistory)
		{
			PendingRoomChat.RemoveAt(0, 1, EAllowShrinking::No);
		}
		PendingRoomChat.Add(Message);
	}
}

void AArenaPlayerState::ClientRoomChatRejected_Implementation(EArenaRoomChatResult Reason)
{
	if (UArenaRoomChatSubsystem* Chat = GetLocalChat())
	{
		Chat->OnRejected.Broadcast(Reason);
	}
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
