// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "GameFramework/Actor.h"
#include "ArenaGrenadeCosmetic.generated.h"

/** A held grenade follows its wielder's team. A projectile keeps the team it was thrown for. */
UCLASS(Abstract, Blueprintable)
class ARENA_API AArenaGrenadeCosmetic : public AActor
{
	GENERATED_BODY()

protected:
	virtual void BeginPlay() override;
	virtual void OnRep_Owner() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void RefreshTeamSource();
	void StopObservingTeam();
	void ApplyTeam(int32 TeamId);

	UFUNCTION()
	void OnWielderTeamChanged(UObject* TeamAgent, int32 PreviousTeamId, int32 NewTeamId);

	TWeakObjectPtr<AActor> ObservedWielder;
};
