// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "AbilitySystem/ArenaGameplayAbility.h"
#include "AbilitySystem/Phases/ArenaGamePhaseAbility.h"
#include "Actor/ArenaEffectActor.h"
#include "ArenaProgressionTestTypes.generated.h"

/** Only the spec is withheld at level one. The real activation and termination RPCs still travel. */
UCLASS(Transient, NotBlueprintable)
class UArenaProgressionTestDelayedPassive : public UArenaGameplayAbility
{
	GENERATED_BODY()

public:
	UArenaProgressionTestDelayedPassive();
	virtual bool ShouldReplicateAbilitySpec(const FGameplayAbilitySpec& AbilitySpec) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	void Finish();
	int32 GetStartCount() const { return StartCount; }

private:
	int32 StartCount = 0;
};

/** A small physics volume using the production effect actor's application and removal policies. */
UCLASS(Transient, NotBlueprintable)
class AArenaProgressionTestChamber : public AArenaEffectActor
{
	GENERATED_BODY()

public:
	AArenaProgressionTestChamber();
	void SetChamberEffect(TSubclassOf<UGameplayEffect> Effect);
	void ApplyToOccupant(AActor* Occupant);

protected:
	virtual void NotifyActorBeginOverlap(AActor* OtherActor) override;
	virtual void NotifyActorEndOverlap(AActor* OtherActor) override;
};

/** Isolated worlds run the real phase system without the map's automatic countdown or score limit. */
UCLASS(Transient, NotBlueprintable)
class UArenaProgressionTestWarmup : public UArenaGamePhaseAbility
{
	GENERATED_BODY()

public:
	UArenaProgressionTestWarmup();
};

UCLASS(Transient, NotBlueprintable)
class UArenaProgressionTestPlaying : public UArenaGamePhaseAbility
{
	GENERATED_BODY()

public:
	UArenaProgressionTestPlaying();
};
