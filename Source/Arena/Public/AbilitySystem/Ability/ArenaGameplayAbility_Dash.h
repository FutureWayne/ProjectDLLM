// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "AbilitySystem/Ability/ArenaGameplayAbility_Mobility.h"
#include "ArenaGameplayAbility_Dash.generated.h"

class UPrimitiveComponent;

/** A directional dash. Wall jump and return both belong to the original activation. */
UCLASS()
class ARENA_API UArenaGameplayAbility_Dash : public UArenaGameplayAbility_Mobility
{
	GENERATED_BODY()

public:
	static bool CanReturnFromDash(const APawn* Pawn);

protected:
	virtual void StartSkill(AArenaCharacter* Character, const UArenaInventoryItemInstance& Item) override;
	virtual void EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

private:
	UFUNCTION()
	void OnReturnPressed(float TimeWaited);

	UFUNCTION()
	void OnWallHit(UPrimitiveComponent* HitComponent, AActor* Other, UPrimitiveComponent* OtherComponent,
		FVector NormalImpulse, const FHitResult& Hit);

	void SetReturnDeadline(double Deadline);

	FVector Start = FVector::ZeroVector;
	double ReturnDeadline = 0.0;
	float WallJumpSpeed = 0.0f;
};
