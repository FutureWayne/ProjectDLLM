// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "GameplayTagContainer.h"
#include "ArenaHeldGrenadeComponent.generated.h"

class UAbilitySystemComponent;

/** Replicates the interval between release and slot recovery on the equipped actor. */
UCLASS(Blueprintable, meta = (BlueprintSpawnableComponent))
class ARENA_API UArenaHeldGrenadeComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UArenaHeldGrenadeComponent();

	void TrackRelease(UAbilitySystemComponent* AbilitySystem, FGameplayTag Slot);

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Grenade")
	void OnReleaseChanged(bool bReleased);

private:
	void HandleCooldownChanged(FGameplayTag Tag, int32 Count);
	void StopTracking();

	UFUNCTION()
	void OnRep_Released();

	UPROPERTY(ReplicatedUsing = OnRep_Released)
	bool bIsReleased = false;

	TWeakObjectPtr<UAbilitySystemComponent> ObservedAbilitySystem;
	FGameplayTag CooldownSlot;
	FDelegateHandle CooldownHandle;
};
