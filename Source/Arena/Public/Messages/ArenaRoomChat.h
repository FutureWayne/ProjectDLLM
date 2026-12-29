// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ArenaRoomChat.generated.h"

UENUM()
enum class EArenaRoomChatMessageType : uint8
{
	Text,
	PlayerJoined
};

/** Immutable at delivery. No actor references survive in the local history. */
USTRUCT()
struct ARENA_API FArenaRoomChatMessage
{
	GENERATED_BODY()

	UPROPERTY()
	EArenaRoomChatMessageType Type = EArenaRoomChatMessageType::Text;

	UPROPERTY()
	int32 SenderId = INDEX_NONE;

	UPROPERTY()
	int32 TeamId = INDEX_NONE;

	UPROPERTY()
	FString SenderName;

	UPROPERTY()
	FString Body;
};

UENUM()
enum class EArenaRoomChatResult : uint8
{
	Accepted,
	Empty,
	TooLong,
	InvalidText,
	RateLimited,
	Unavailable
};

struct ARENA_API FArenaRoomChatRules
{
	static constexpr int32 MaxCharacters = 200;
	static constexpr int32 MaxMessages = 4;
	static constexpr double WindowSeconds = 5.0;

	static EArenaRoomChatResult Validate(FString& InOutBody);
	EArenaRoomChatResult Accept(FString& InOutBody, double NowSeconds);

private:
	TArray<double, TInlineAllocator<MaxMessages>> SentAt;
};
