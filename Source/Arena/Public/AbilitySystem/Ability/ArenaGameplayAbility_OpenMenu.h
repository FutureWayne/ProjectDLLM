// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "AbilitySystem/ArenaGameplayAbility.h"
#include "ArenaGameplayAbility_OpenMenu.generated.h"

class UArenaGameMenu;
class UCommonActivatableWidget;

/** Owns one local CommonUI session. The configured menu decides whether the player may open it. */
UCLASS()
class ARENA_API UArenaGameplayAbility_OpenMenu : public UArenaGameplayAbility
{
	GENERATED_BODY()

public:
	UArenaGameplayAbility_OpenMenu(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

protected:
	virtual bool CanActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;

	virtual void ActivateAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;

	virtual void InputPressed(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo) override;

	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
	/** Leave empty to use the project's default in-game menu. */
	UPROPERTY(EditDefaultsOnly, Category = "Menu")
	TSubclassOf<UArenaGameMenu> MenuClass;

	TSubclassOf<UArenaGameMenu> ResolveMenu(const APlayerController* Player) const;
	void HandleScreenDeactivated();

	TWeakObjectPtr<UCommonActivatableWidget> Screen;
};
