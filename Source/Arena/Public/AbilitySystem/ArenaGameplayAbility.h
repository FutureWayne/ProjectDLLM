// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "ArenaGameplayAbility.generated.h"

class UArenaCameraMode;
class AArenaPlayerController;
class UArenaAbilitySystemComponent;
class AArenaCharacter;

/**
 * EArenaAbilityActivationGroup
 *
 *	Defines how an ability activates in relation to other abilities.
 */
UENUM(BlueprintType)
enum class EArenaAbilityActivationGroup : uint8
{
	// Ability runs independently of all other abilities.
	Independent,

	// Ability is canceled and replaced by other exclusive abilities.
	Exclusive_Replaceable,

	// Ability blocks all other exclusive abilities from activating.
	Exclusive_Blocking,

	MAX	UMETA(Hidden)
};


/**
 * EArenaAbilityActivationPolicy
 *
 *	Defines how an ability is meant to activate.
 */
UENUM(BlueprintType)
enum class EArenaAbilityActivationPolicy : uint8
{
	// Try to activate the ability when the input is triggered.
	OnInputTriggered,

	// Continually try to activate the ability while the input is active.
	WhileInputActive,

	// Try to activate the ability when an avatar is assigned.
	OnSpawn
};

/**
 * 
 */
UCLASS()
class ARENA_API UArenaGameplayAbility : public UGameplayAbility
{
	GENERATED_BODY()
	
	friend class UArenaAbilitySystemComponent;
	
public:
	UArenaGameplayAbility(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());
	
	UFUNCTION(BlueprintCallable, Category = "Arena|Ability")
	AController* GetControllerFromActorInfo() const;

	UFUNCTION(BlueprintCallable, Category = "Arena|Ability")
	AArenaCharacter* GetArenaCharacterFromActorInfo() const;

	UFUNCTION(BlueprintCallable, Category = "Arena|Ability")
	UArenaAbilitySystemComponent* GetArenaAbilitySystemComponentFromActorInfo() const;

	UFUNCTION(BlueprintCallable, Category = "Arena|Ability")
	AArenaPlayerController* GetArenaPlayerControllerFromActorInfo() const;

	/** Optional immutable input for predicted activations that must agree on the requested action. */
	virtual bool BuildInputEvent(const FGameplayAbilitySpec& Spec, FGameplayEventData& OutEvent) const { return false; }

	/** Return true to consume an input command without predicting another activation. */
	virtual bool HandleInputCommand(const FGameplayEventData& Input) { return false; }

	// Returns true if the requested activation group is a valid transition.
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Arena|Ability", Meta = (ExpandBoolAsExecs = "ReturnValue"))
	bool CanChangeActivationGroup(EArenaAbilityActivationGroup NewGroup) const;

	// Tries to change the activation group.  Returns true if it successfully changed.
	UFUNCTION(BlueprintCallable, BlueprintPure = false, Category = "Arena|Ability", Meta = (ExpandBoolAsExecs = "ReturnValue"))
	bool ChangeActivationGroup(EArenaAbilityActivationGroup NewGroup);

	// Sets the ability's camera mode.
	UFUNCTION(BlueprintCallable, Category = "Arena|Ability")
	void SetCameraMode(TSubclassOf<UArenaCameraMode> CameraMode);

	// Clears the ability's camera mode.  Automatically called if needed when the ability ends.
	UFUNCTION(BlueprintCallable, Category = "Arena|Ability")
	void ClearCameraMode();

	void TryActivateAbilityOnSpawn(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) const;

protected:
	//~UGameplayAbility interface
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;
	virtual void SetCanBeCanceled(bool bCanBeCanceled) override;
	virtual void OnGiveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;
	//~End of UGameplayAbility interface

	virtual void OnPawnAvatarSet();

	/** Called when this ability is granted to the ability system component. */
	UFUNCTION(BlueprintImplementableEvent, Category = Ability, DisplayName = "OnAbilityAdded")
	void K2_OnAbilityAdded();

	/** Called when this ability is removed from the ability system component. */
	UFUNCTION(BlueprintImplementableEvent, Category = Ability, DisplayName = "OnAbilityRemoved")
	void K2_OnAbilityRemoved();

	/** Called when the ability system is initialized with a pawn avatar. */
	UFUNCTION(BlueprintImplementableEvent, Category = Ability, DisplayName = "OnPawnAvatarSet")
	void K2_OnPawnAvatarSet();

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|Ability Activation")
	EArenaAbilityActivationPolicy ActivationPolicy;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Arena|Ability Activation")
	EArenaAbilityActivationGroup ActivationGroup;

	// Current camera mode set by the ability.
	TSubclassOf<UArenaCameraMode> ActiveCameraMode;

public:
	FORCEINLINE EArenaAbilityActivationPolicy GetActivationPolicy() const { return ActivationPolicy; }
	FORCEINLINE EArenaAbilityActivationGroup GetActivationGroup() const { return ActivationGroup; }
};
