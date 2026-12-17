// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Subsystems/GameInstanceSubsystem.h"
#include "ArenaLobbySessionSubsystem.generated.h"

class UNetDriver;
class UWorld;
struct FOnlineResultInformation;
namespace ENetworkFailure { enum Type : int; }

/**
 * Translates lobby-specific network and session failures (full 3v3 lobby, host-initiated
 * lobby closure, or abrupt listen-server host disconnect) into user-facing error payloads
 * for UCommonSessionSubsystem / UCommonGameInstance recovery.
 */
UCLASS()
class ARENA_API UArenaLobbySessionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	//~ Begin USubsystem Interface
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	//~ End USubsystem Interface

	/**
	 * Classifies a network failure for lobby admission and host-departure UX.
	 * Leaves InOutResult unchanged for non-lobby or unrecognized errors.
	 */
	static void ClassifyLobbyNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType,
		const FString& RawReason, FOnlineResultInformation& InOutResult);

private:
	void HandleTranslateNetworkFailure(UWorld* World, UNetDriver* NetDriver, ENetworkFailure::Type FailureType,
		const FString& RawReason, FOnlineResultInformation& InOutResult);
};
