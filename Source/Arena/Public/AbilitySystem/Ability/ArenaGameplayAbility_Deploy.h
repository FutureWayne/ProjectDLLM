// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "AbilitySystem/Ability/ArenaGameplayAbility_FromSkillItem.h"
#include "ArenaGameplayAbility_Deploy.generated.h"

class UAnimMontage;

/** The item's deployment definition selects the actor and its server-side behavior. */
UCLASS()
class ARENA_API UArenaGameplayAbility_Deploy : public UArenaGameplayAbility_FromSkillItem
{
	GENERATED_BODY()

protected:
	virtual FGameplayTag GetSkillSlot() const override;
	virtual bool CanUseSkill(const AArenaCharacter* Character, const UArenaInventoryItemInstance& Item) const override;
	virtual void StartSkill(AArenaCharacter* Character, const UArenaInventoryItemInstance& Item) override;

private:
	UPROPERTY(EditDefaultsOnly, Category = "Animation")
	TObjectPtr<UAnimMontage> Forward;
};
