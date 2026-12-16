// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Engine/DataAsset.h"
#include "UObject/SoftObjectPtr.h"
#include "ArenaMenuMusicSet.generated.h"

class USoundBase;
class UWorld;

/** Each menu world defines a music stage. Unlisted worlds release menu music to gameplay. */
UCLASS()
class ARENA_API UArenaMenuMusicSet : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Menu Music")
	TMap<TSoftObjectPtr<UWorld>, TSoftObjectPtr<USoundBase>> Tracks;

	/** Applies when changing tracks, never at the loop point. */
	UPROPERTY(EditAnywhere, Category = "Menu Music", meta = (ClampMin = "0.0", Units = "s"))
	float CrossfadeSeconds = 1.25f;
};
