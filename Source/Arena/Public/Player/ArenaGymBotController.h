// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "GameFramework/Controller.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "Teams/ArenaTeamAgentInterface.h"
#include "ArenaGymBotController.generated.h"

class AArenaCharacter;
class AArenaGymPatrolPoint;
struct FArenaEliminationMessage;

/** Drives a regular Arena pawn on the server. One player state per lane, including across respawns. */
UCLASS(NotPlaceable)
class ARENA_API AArenaGymBotController : public AController, public IArenaTeamAgentInterface
{
	GENERATED_BODY()

public:
	AArenaGymBotController();

	void StartPatrol(AArenaGymPatrolPoint* Point, TSubclassOf<AArenaCharacter> CharacterClass);

	virtual FGenericTeamId GetGenericTeamId() const override;
	virtual FOnArenaTeamIndexChangedDelegate* GetOnTeamIndexChangedDelegate() override { return &TeamChanged; }
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

protected:
	virtual void OnUnPossess() override;

private:
	void SpawnTarget();
	void HandleTargetDeath(FGameplayTag Channel, const FArenaEliminationMessage& Message);

	UPROPERTY()
	TSubclassOf<AArenaCharacter> TargetClass;

	UPROPERTY()
	FOnArenaTeamIndexChangedDelegate TeamChanged;

	TWeakObjectPtr<AArenaGymPatrolPoint> Route;
	FGameplayMessageListenerHandle EliminationListener;
	FTimerHandle RespawnTimer;
	bool bMovingToEnd = true;
	bool bStopping = false;
};
