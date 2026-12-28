// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "AbilitySystem/Ability/ArenaGameplayAbility_Mobility.h"
#include "ArenaGameplayAbility_Roll.generated.h"

class AArenaTacticalGrenade;
class UGameplayEffect;

/** Ground roll with optional primary refresh or a single kick per grenade. */
UCLASS()
class ARENA_API UArenaGameplayAbility_Roll : public UArenaGameplayAbility_Mobility
{
	GENERATED_BODY()

protected:
	virtual bool CanUseSkill(const AArenaCharacter* Character, const UArenaInventoryItemInstance& Item) const override;
	virtual void StartSkill(AArenaCharacter* Character, const UArenaInventoryItemInstance& Item) override;
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
	UPROPERTY(EditDefaultsOnly, Category = "Movement")
	TSubclassOf<UGameplayEffect> ImmunityEffect;

	void KickGrenades();

	float KickSpeed = 0.0f;
	TSet<TWeakObjectPtr<AArenaTacticalGrenade>> Kicked;
	FTimerHandle KickTimer;
};
