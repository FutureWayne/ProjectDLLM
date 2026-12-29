// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Messages/ArenaRoomChat.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "ArenaRoomChatSubsystem.generated.h"

class AArenaPlayerState;
class UArenaRoomChatWidget;
class UGameInstance;

/** Only messages actually delivered to this player, including their own server echoes. */
UCLASS()
class ARENA_API UArenaRoomChatSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	static constexpr int32 MaxHistory = 100;

	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	bool CanChat() const;
	bool HasChatShortcut() const { return ShortcutTarget.IsValid(); }
	void OpenFromShortcut();
	bool IsEditing() const { return Editor.IsValid(); }
	EArenaRoomChatResult Submit(FString Body);
	const TArray<FArenaRoomChatMessage>& GetHistory() const { return History; }

	DECLARE_MULTICAST_DELEGATE_OneParam(FOnMessage, const FArenaRoomChatMessage&);
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnRejected, EArenaRoomChatResult);
	FOnMessage OnMessage;
	FOnRejected OnRejected;
	FSimpleMulticastDelegate OnShortcutChanged;
	FSimpleMulticastDelegate OnHistoryCleared;
	FSimpleMulticastDelegate OnTravel;

private:
	friend class AArenaPlayerState;
	friend class UArenaRoomChatWidget;

	AArenaPlayerState* GetLocalPlayerState() const;
	void Receive(const FArenaRoomChatMessage& Message);
	void HandleSeamlessTravel(UWorld* World, const FString& Destination);
	void HandleTransition(UWorld* World);
	void HandleWorldChanged(UGameInstance* Instance, UWorld* Previous, UWorld* Current);
	void ClearRoom();

	TWeakObjectPtr<UArenaRoomChatWidget> ShortcutTarget;
	TWeakObjectPtr<UArenaRoomChatWidget> Editor;
	TWeakObjectPtr<UWorld> TransitionSource;
	TArray<FArenaRoomChatMessage> History;
	int32 PendingPreviewCount = 0;
};
