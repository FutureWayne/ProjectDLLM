// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "GameFramework/Actor.h"
#include "ArenaRespawnGate.generated.h"

class APlayerState;

/** The wall remains solid to opponents and projectiles. Only friendly movement passes after the start. */
UCLASS(Abstract)
class ARENA_API AArenaRespawnGate : public AActor
{
	GENERATED_BODY()

public:
	bool IsOpen() const { return bOpen; }

	// Preserve the team assignments on existing level instances of B_RespawnWall.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Arena|Respawn")
	int32 TeamID = 1;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Respawn")
	void OnGateOpened();

private:
	void OpenGate();
	void HandleRosterChanged(APlayerState* Player, bool bAdded);
	void UpdatePassage(APawn* Pawn, int32 TeamId);

	UFUNCTION()
	void HandlePawnSet(APlayerState* Player, APawn* NewPawn, APawn* OldPawn);

	UFUNCTION()
	void HandleTeamChanged(UObject* TeamAgent, int32 OldTeamId, int32 NewTeamId);

	bool bOpen = false;
};
