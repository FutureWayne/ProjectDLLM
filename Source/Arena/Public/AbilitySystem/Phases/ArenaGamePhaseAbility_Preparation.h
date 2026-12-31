// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "AbilitySystem/Phases/ArenaGamePhaseAbility.h"
#include "TimerManager.h"
#include "ArenaGamePhaseAbility_Preparation.generated.h"

class UGameplayEffect;

/** One server clock for the whole room, including players still loading the match. */
UCLASS(Abstract)
class ARENA_API UArenaGamePhaseAbility_Preparation : public UArenaGamePhaseAbility
{
	GENERATED_BODY()

protected:
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Preparation", meta = (ClampMin = "1", Units = "s"))
	float PreparationSeconds = 30.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Preparation")
	TSubclassOf<UGameplayEffect> PreparationEffect;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Preparation")
	TSubclassOf<UArenaGamePhaseAbility> PlayingPhase;

private:
	void StartCombat();

	FTimerHandle PreparationTimer;
};
