// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Player/ArenaPlayerState.h"
#include "ArenaLobbyTestPlayerState.generated.h"

/** Hold real seat-conflict replies until the test delivers them to the client. */
UCLASS(Transient, NotBlueprintable)
class AArenaLobbyTestPlayerState : public AArenaPlayerState
{
	GENERATED_BODY()

public:
	virtual void ClientLobbySlotTaken_Implementation(uint32 RequestId) override
	{
		ConflictReplies.Add(RequestId);
	}

	void DeliverConflictReply(int32 Index)
	{
		Super::ClientLobbySlotTaken_Implementation(ConflictReplies[Index]);
	}

	TArray<uint32> ConflictReplies;
};
