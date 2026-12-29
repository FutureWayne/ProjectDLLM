// Copyright Ludens Studio. All Rights Reserved.

#include "System/ArenaRoomChatSubsystem.h"

#include "CommonSessionSubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Player/ArenaPlayerState.h"
#include "UI/ArenaRoomChatWidget.h"

void UArenaRoomChatSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	FWorldDelegates::OnSeamlessTravelStart.AddUObject(this, &ThisClass::HandleSeamlessTravel);
	FWorldDelegates::OnSeamlessTravelTransition.AddUObject(this, &ThisClass::HandleTransition);
	FWorldDelegates::OnGameInstanceWorldChanged.AddUObject(this, &ThisClass::HandleWorldChanged);
	if (UCommonSessionSubsystem* Session = UGameInstance::GetSubsystem<UCommonSessionSubsystem>(GetLocalPlayer()->GetGameInstance()))
	{
		Session->OnSessionConnectionFailureEvent.AddWeakLambda(this, [this](const FOnlineResultInformation&)
		{
			ClearRoom();
		});
		Session->OnSessionCleanupCompleteEvent.AddWeakLambda(this, [this](bool)
		{
			ClearRoom();
		});
	}
}

void UArenaRoomChatSubsystem::Deinitialize()
{
	FWorldDelegates::OnSeamlessTravelStart.RemoveAll(this);
	FWorldDelegates::OnSeamlessTravelTransition.RemoveAll(this);
	FWorldDelegates::OnGameInstanceWorldChanged.RemoveAll(this);
	if (UGameInstance* Instance = GetLocalPlayer()->GetGameInstance())
	{
		if (UCommonSessionSubsystem* Session = Instance->GetSubsystem<UCommonSessionSubsystem>())
		{
			Session->OnSessionConnectionFailureEvent.RemoveAll(this);
			Session->OnSessionCleanupCompleteEvent.RemoveAll(this);
		}
	}
	ClearRoom();
	Super::Deinitialize();
}

AArenaPlayerState* UArenaRoomChatSubsystem::GetLocalPlayerState() const
{
	const APlayerController* Controller = GetLocalPlayer()->GetPlayerController(GetWorld());
	return IsValid(Controller) ? Controller->GetPlayerState<AArenaPlayerState>() : nullptr;
}

bool UArenaRoomChatSubsystem::CanChat() const
{
	const AArenaPlayerState* State = GetLocalPlayerState();
	return IsValid(State) && State->CanUseRoomChat();
}

void UArenaRoomChatSubsystem::OpenFromShortcut()
{
	if (UArenaRoomChatWidget* Target = ShortcutTarget.Get())
	{
		Target->TryOpen();
	}
}

EArenaRoomChatResult UArenaRoomChatSubsystem::Submit(FString Body)
{
	AArenaPlayerState* State = GetLocalPlayerState();
	if (!IsValid(State) || !State->CanUseRoomChat())
	{
		return EArenaRoomChatResult::Unavailable;
	}

	const EArenaRoomChatResult Result = FArenaRoomChatRules::Validate(Body);
	if (Result == EArenaRoomChatResult::Accepted)
	{
		State->ServerSendRoomChat(Body);
	}
	return Result;
}

void UArenaRoomChatSubsystem::Receive(const FArenaRoomChatMessage& Message)
{
	if (History.Num() == MaxHistory)
	{
		History.RemoveAt(0, 1, EAllowShrinking::No);
	}
	History.Add(Message);
	// First-login messages can arrive before the layout exists or while it is loading.
	PendingPreviewCount = FMath::Min(PendingPreviewCount + 1, History.Num());
	OnMessage.Broadcast(Message);
}

void UArenaRoomChatSubsystem::HandleSeamlessTravel(UWorld* World, const FString& Destination)
{
	if (World == GetWorld())
	{
		PendingPreviewCount = 0;
		OnTravel.Broadcast();
	}
}

void UArenaRoomChatSubsystem::HandleTransition(UWorld* World)
{
	// Mark both the transition map and the destination switch. A failed travel never sets this marker.
	if (World == GetWorld())
	{
		TransitionSource = World;
	}
}

void UArenaRoomChatSubsystem::HandleWorldChanged(UGameInstance* Instance, UWorld* Previous, UWorld* Current)
{
	if (Instance != GetLocalPlayer()->GetGameInstance())
	{
		return;
	}

	if (!Previous || !Current || !TransitionSource.HasSameIndexAndSerialNumber(TWeakObjectPtr<UWorld>(Previous)))
	{
		ClearRoom();
	}
	TransitionSource.Reset();
}

void UArenaRoomChatSubsystem::ClearRoom()
{
	History.Reset();
	PendingPreviewCount = 0;
	Editor.Reset();
	TransitionSource.Reset();
	OnHistoryCleared.Broadcast();
}
