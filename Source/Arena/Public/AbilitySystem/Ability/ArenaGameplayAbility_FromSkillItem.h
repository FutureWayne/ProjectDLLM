// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "AbilitySystem/ArenaGameplayAbility.h"
#include "ArenaGameplayAbility_FromSkillItem.generated.h"

class UArenaInventoryItemInstance;

/** A skill granted by an inventory item. A predicted press identifies the configuration seen by the owner. */
UCLASS(Abstract)
class ARENA_API UArenaGameplayAbility_FromSkillItem : public UArenaGameplayAbility
{
	GENERATED_BODY()

public:
	virtual bool BuildInputEvent(const FGameplayAbilitySpec& Spec, FGameplayEventData& OutEvent) const override;
	virtual bool ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayEventData* Payload) const override;

protected:
	virtual bool CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;

	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual FGameplayTag GetSkillSlot() const PURE_VIRTUAL(UArenaGameplayAbility_FromSkillItem::GetSkillSlot, return FGameplayTag(););
	virtual bool CanUseSkill(const AArenaCharacter* Character, const UArenaInventoryItemInstance& Item) const
		PURE_VIRTUAL(UArenaGameplayAbility_FromSkillItem::CanUseSkill, return false;);
	virtual void StartSkill(AArenaCharacter* Character, const UArenaInventoryItemInstance& Item)
		PURE_VIRTUAL(UArenaGameplayAbility_FromSkillItem::StartSkill, );

	const UArenaInventoryItemInstance* ResolveSkill(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const;
	void NotifyCooldown(AArenaCharacter* Character, FGameplayTag Slot, float Duration) const;
	void Finish();
};
