// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Engine/TargetPoint.h"
#include "ArenaGymPatrolPoint.generated.h"

/** Place at capsule center. Drag the local endpoint to change the patrol line. */
UCLASS()
class ARENA_API AArenaGymPatrolPoint : public ATargetPoint
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, Category = "Combat Gym", meta = (MakeEditWidget = "true"))
	FVector EndOffset = FVector(0.0, 1000.0, 0.0);

	UPROPERTY(EditAnywhere, Category = "Combat Gym", meta = (ClampMin = "0", Units = "cm/s"))
	float PatrolSpeed = 260.0f;

	UPROPERTY(EditAnywhere, Category = "Combat Gym", meta = (ClampMin = "0.25", Units = "s"))
	float RespawnDelay = 2.0f;

	UPROPERTY(EditAnywhere, Category = "Combat Gym")
	FString Callsign = TEXT("BOT");
};
