// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Subsystems/GameInstanceSubsystem.h"
#include "TimerManager.h"
#include "ArenaMenuMusicSubsystem.generated.h"

class AArenaLobbyGameState;
class AGameStateBase;
class FArenaLobbyMusicGenerator;
class UAudioComponent;
class USoundBase;
class UWorld;

/** Owns the local menu mix across widget changes and world travel. */
UCLASS()
class ARENA_API UArenaMenuMusicSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Deinitialize() override;

	void OnWorldBeginPlay(UWorld& World);

	/** Override the current world track for a menu stage. Pass null to fade to silence. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Audio")
	void SetMenuMusic(USoundBase* Track, float FadeSeconds);

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FArenaLobbyReadyNetworkTest;
#endif

	void StartLobbyMusic(UWorld& World);
	void LoadLobbyTracks();
	void HandleGameStateSet(AGameStateBase* GameState);
	void RefreshLobbyMusic();
	void HandleWorldTearDown(UWorld* World);
	void StopLobbyMusic();

	TWeakObjectPtr<UWorld> LobbyWorld;
	TWeakObjectPtr<AArenaLobbyGameState> LobbyState;
	TSharedPtr<FArenaLobbyMusicGenerator> LobbyGenerator;
	FTimerHandle TrackRetryTimer;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> CurrentMusic = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> FadingMusic = nullptr;
};
