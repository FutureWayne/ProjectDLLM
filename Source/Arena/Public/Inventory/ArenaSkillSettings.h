// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "ArenaSkillSettings.generated.h"

class UArenaGroundAreaDefinition;

/** Optional behavior for a movement item. A freshly granted item uses its ability's base behavior. */
USTRUCT()
struct ARENA_API FArenaMobilitySettings
{
	GENERATED_BODY()

	UPROPERTY()
	float KickSpeedCmPerSec = 0.0f;

	UPROPERTY()
	float WallJumpSpeedCmPerSec = 0.0f;

	UPROPERTY()
	float ReturnWindowSeconds = 0.0f;

	UPROPERTY()
	bool bRefreshPrimary = false;

	bool IsValid() const;
	bool operator==(const FArenaMobilitySettings& Other) const = default;
};

/** Per-item overrides. The deployment class, payload and base parameters come from the item's DeployDef. */
USTRUCT()
struct ARENA_API FArenaDeploymentSettings
{
	GENERATED_BODY()

	UPROPERTY()
	TObjectPtr<const UArenaGroundAreaDefinition> GroundArea;

	UPROPERTY()
	float AmbushRadiusCm = 0.0f;

	UPROPERTY()
	float RepelSpeedCmPerSec = 0.0f;

	UPROPERTY()
	int32 ReturnAfterDrops = 0;

	UPROPERTY()
	bool bAimAtTarget = false;

	UPROPERTY()
	bool bFollowCaster = false;

	bool IsValid() const;
	bool operator==(const FArenaDeploymentSettings& Other) const = default;
};

/** Carried by GAS prediction. Only the server's own item supplies the actual settings. */
USTRUCT()
struct ARENA_API FArenaSkillInput
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 ConfigurationRevision = 0;
};
