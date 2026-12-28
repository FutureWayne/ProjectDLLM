// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "AbilitySystem/Ability/ArenaGameplayAbility_FromSkillItem.h"
#include "ArenaGameplayAbility_Mobility.generated.h"

class UAnimMontage;

/** Shared directional montage, cue, root motion and lifetime for predicted movement. */
UCLASS(Abstract)
class ARENA_API UArenaGameplayAbility_Mobility : public UArenaGameplayAbility_FromSkillItem
{
	GENERATED_BODY()

protected:
	virtual FGameplayTag GetSkillSlot() const override;
	virtual bool CanUseSkill(const AArenaCharacter* Character, const UArenaInventoryItemInstance& Item) const override;
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

	void StartMotion(AArenaCharacter* Character, FVector MoveDirection, float InputWindowSeconds = 0.0f);

	FVector Direction = FVector::ZeroVector;

private:
	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "1.0"))
	float Speed = 800.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (ClampMin = "0.01"))
	float MotionSeconds = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Movement", meta = (Categories = "GameplayCue"))
	FGameplayTag MovementCue;

	UPROPERTY(EditDefaultsOnly, Category = "Animation")
	TObjectPtr<UAnimMontage> Forward;

	UPROPERTY(EditDefaultsOnly, Category = "Animation")
	TObjectPtr<UAnimMontage> Backward;

	UPROPERTY(EditDefaultsOnly, Category = "Animation")
	TObjectPtr<UAnimMontage> Left;

	UPROPERTY(EditDefaultsOnly, Category = "Animation")
	TObjectPtr<UAnimMontage> Right;

	FTimerHandle FinishTimer;
};
