// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Ability/ArenaGameplayAbility_FromGrenade.h"
#include "Inventory/ArenaShurikenItemInstance.h"
#include "Inventory/ArenaTacticalGrenadeItemInstance.h"
#include "ArenaGameplayAbility_GrenadeFire.generated.h"

/** A primary press identifies both the current volley and the source item's configuration. */
USTRUCT()
struct ARENA_API FArenaBladeInput : public FArenaBladeCommand
{
	GENERATED_BODY()

	UPROPERTY()
	uint32 ConfigurationRevision = 0;
};

/** Target and avatar travel in the corresponding gameplay event fields. */
USTRUCT()
struct ARENA_API FArenaTacticalInput
{
	GENERATED_BODY()

	UPROPERTY()
	EArenaTacticalAction Action = EArenaTacticalAction::Throw;

	UPROPERTY()
	uint32 Revision = 0;

	UPROPERTY()
	uint32 ConfigurationRevision = 0;
};

UCLASS()
class ARENA_API UArenaGameplayAbility_GrenadeFire : public UArenaGameplayAbility_FromGrenade
{
	GENERATED_BODY()
	
public:

	UArenaGameplayAbility_GrenadeFire(const FObjectInitializer& ObjectInitializer);
	
	static UArenaGameplayAbility_GrenadeFire* FindSecondary(const APawn* Pawn);
	FArenaTacticalCommand GetTacticalCommand() const;

	virtual bool BuildInputEvent(const FGameplayAbilitySpec& Spec, FGameplayEventData& OutEvent) const override;
	virtual bool HandleInputCommand(const FGameplayEventData& Input) override;

	// ~Begin UGameplayAbility Interface
	virtual bool ShouldAbilityRespondToEvent(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayEventData* Payload) const override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual bool CheckCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const override;
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* OptionalRelevantTags) const override;
	virtual bool CommitAbilityCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const bool ForceCooldown, FGameplayTagContainer* OptionalRelevantTags) override;
	virtual void ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const override;
	// ~End UGameplayAbility Interface

protected:
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;
	virtual void OnRemoveAbility(const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilitySpec& Spec) override;

	/** The in-hand timer belongs to the ADS graph until authority transfers the fuse to a projectile. */
	UFUNCTION(BlueprintCallable, Category = "Grenade")
	void TrackCookTimer(FTimerHandle Timer);

	/** A montage can end before its release notify, or during an already started burst. */
	UFUNCTION(BlueprintCallable, Category = "Grenade")
	void EndIfAwaitingRelease();

	UFUNCTION(BlueprintCallable, Category = "Grenade", meta = (DisplayName = "Spawn Grenade"))
	AArenaGrenadeBase* SpawnGrenade(FVector SpawnLocation, FRotator SpawnRotation);

	UFUNCTION(BlueprintCallable, Category = "Grenade", meta = (DisplayName = "BroadCast Cooldown Message"))
	void BroadCastCooldownMessage();

private:
	/** Keep the original montage and fuse running while processing an additional press. */
	UFUNCTION(Server, Reliable)
	void ServerFollowUp(const FGameplayEventData& Input);

	bool IsFollowUp(const FGameplayEventData& Input) const;
	bool CanPerformFollowUp(const FGameplayEventData& Input) const;
	void PerformFollowUp(const FGameplayEventData& Input);
	void PerformBladeAction(const FGameplayEventData& Input);
	bool HasGrantedSource(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo) const;

	void ClearCookTimer();

	FTimerHandle CookTimer;
	bool bHasReleased = false;
};
