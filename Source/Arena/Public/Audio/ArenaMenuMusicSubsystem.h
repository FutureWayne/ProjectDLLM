// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Subsystems/GameInstanceSubsystem.h"
#include "ArenaMenuMusicSubsystem.generated.h"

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
	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> CurrentMusic = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> FadingMusic = nullptr;
};
