// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "UObject/SoftObjectPtr.h"
#include "ArenaCombatUISettings.generated.h"

class UArenaCombatHint;
class UArenaGameMenu;

/** Optional local UI assets. Neither class is required for server-side equipment or gameplay. */
UCLASS(Config = Game, DefaultConfig, meta = (DisplayName = "Arena Combat UI"))
class ARENA_API UArenaCombatUISettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(Config, EditAnywhere, Category = "Combat UI")
	TSoftClassPtr<UArenaGameMenu> ScreenClass;

	UPROPERTY(Config, EditAnywhere, Category = "Combat UI")
	TSoftClassPtr<UArenaCombatHint> HintClass;
};
