// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "ArenaGameplayAbility.h"
#include "NativeGameplayTags.h"
#include "ArenaAbilitySystemComponent.generated.h"

ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_Gameplay_AbilityInputBlocked);

/**
 * 
 */
UCLASS(meta=(BlueprintSpawnableComponent))
class ARENA_API UArenaAbilitySystemComponent : public UAbilitySystemComponent
{
	GENERATED_BODY()

public:
	UArenaAbilitySystemComponent(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	//~UActorComponent interface
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	//~End of UActorComponent interface

	virtual void InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor) override;
	virtual void DestroyActiveState() override;

	/** Shared by initial activations, follow-up inputs and server-side command handlers. */
	static bool CanUsePlayerInput(const APawn* Pawn);
	static bool CanUseCombatInput(const APawn* Pawn);
	bool IsUsingItemAbility() const;

	/** Invalidates local observers. The inventory items and ability instances own their actions. */
	FSimpleMulticastDelegate OnCombatActionChanged;

	void AbilityInputTagPressed(const FGameplayTag& InputTag);
	void AbilityInputTagReleased(const FGameplayTag& InputTag);

	/** Whether an ability for this input is active and its input is still held locally. */
	bool IsAbilityInputActive(const FGameplayTag& InputTag) const;

	void ProcessAbilityInput(float DeltaTime, bool bGamePaused, bool bChatOpen = false);
	void ClearAbilityInput();

	typedef TFunctionRef<bool(const UArenaGameplayAbility* ArenaAbility, FGameplayAbilitySpecHandle Handle)> TShouldCancelAbilityFunc;
	void CancelAbilitiesByFunc(const TShouldCancelAbilityFunc& ShouldCancelFunc, bool bReplicateCancelAbility);

	bool IsActivationGroupBlocked(EArenaAbilityActivationGroup Group) const;
	void AddAbilityToActivationGroup(EArenaAbilityActivationGroup Group, UArenaGameplayAbility* ArenaAbility);
	void RemoveAbilityFromActivationGroup(EArenaAbilityActivationGroup Group, const UArenaGameplayAbility* ArenaAbility);
	void CancelActivationGroupAbilities(EArenaAbilityActivationGroup Group, UArenaGameplayAbility* IgnoreArenaAbility, bool bReplicateCancelAbility);

protected:
	virtual void OnUnregister() override;
	virtual void OnGiveAbility(FGameplayAbilitySpec& Spec) override;
	virtual void OnRep_ActivateAbilities() override;
	virtual void ClientEndAbility_Implementation(FGameplayAbilitySpecHandle Handle, FGameplayAbilityActivationInfo ActivationInfo) override;
	virtual void ClientCancelAbility_Implementation(FGameplayAbilitySpecHandle Handle, FGameplayAbilityActivationInfo ActivationInfo) override;

	void TryActivateAbilitiesOnSpawn();
	
	virtual void NotifyAbilityActivated(const FGameplayAbilitySpecHandle Handle, UGameplayAbility* Ability) override;
	virtual void NotifyAbilityEnded(FGameplayAbilitySpecHandle Handle, UGameplayAbility* Ability, bool bWasCancelled) override;

	virtual void AbilitySpecInputPressed(FGameplayAbilitySpec& Spec) override;
	virtual void AbilitySpecInputReleased(FGameplayAbilitySpec& Spec) override;
	
protected:
	
	// Handles to abilities that had their input pressed this frame.
	TArray<FGameplayAbilitySpecHandle> InputPressedSpecHandles;

	// Handles to abilities that had their input released this frame.
	TArray<FGameplayAbilitySpecHandle> InputReleasedSpecHandles;

	// Handles to abilities that have their input held.
	TArray<FGameplayAbilitySpecHandle> InputHeldSpecHandles;
	
	// Number of abilities running in each activation group.
	int32 ActivationGroupCounts[static_cast<uint8>(EArenaAbilityActivationGroup::MAX)];

private:
	using FServerStart = TPair<FGameplayAbilitySpecHandle, FPredictionKey>;
	void ForgetPendingStart(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActivationInfo& ActivationInfo);
	void ClearPendingStartTimer(const FServerStart& Start);
	void RetryPendingStart(FServerStart Start);

	TMap<FServerStart, FTimerHandle> PendingStartTimers;

	UPROPERTY(Transient)
	TMap<FGameplayAbilitySpecHandle, FGameplayEventData> PressedInputs;

	bool bPreserveActiveStateOnUnregister = false;
};
