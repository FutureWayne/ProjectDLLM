// Copyright Ludens Studio. All Rights Reserved.

#include "AbilitySystem/Ability/ArenaGameplayAbility_Mobility.h"

#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "Animation/AnimMontage.h"
#include "Character/ArenaCharacter.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "Inventory/InventoryFragment_LoadoutItemData.h"
#include "TimerManager.h"

FGameplayTag UArenaGameplayAbility_Mobility::GetSkillSlot() const
{
	return TAG_LoadoutType_Ability_MovementAbility;
}

bool UArenaGameplayAbility_Mobility::CanUseSkill(const AArenaCharacter* Character, const UArenaInventoryItemInstance& Item) const
{
	return Item.GetSkillSettings<FArenaMobilitySettings>() != nullptr;
}

void UArenaGameplayAbility_Mobility::StartMotion(AArenaCharacter* Character, FVector MoveDirection, float InputWindowSeconds)
{
	NotifyCooldown(Character, TAG_LoadoutType_Ability_MovementAbility, GetCooldownTimeRemaining());
	Character->UnCrouch();
	Direction = MoveDirection.IsNearlyZero() ? Character->GetActorForwardVector() : MoveDirection;
	const FVector Local = Character->GetActorTransform().InverseTransformVectorNoScale(Direction);
	UAnimMontage* Montage = FMath::Abs(Local.X) >= FMath::Abs(Local.Y) ?
		(Local.X >= 0.0f ? Forward : Backward) : (Local.Y >= 0.0f ? Right : Left);
	UArenaAbilitySystemComponent* ASC = Character->GetArenaAbilitySystemComponent();
	if (Montage)
	{
		ASC->PlayMontage(this, GetCurrentActivationInfo(), Montage, 1.0f);
	}

	if (MovementCue.IsValid() && Character->HasAuthority())
	{
		FGameplayCueParameters Parameters;
		Parameters.Normal = Direction;
		Parameters.RawMagnitude = Speed;
		Parameters.NormalizedMagnitude = MotionSeconds;
		ASC->ExecuteGameplayCue(MovementCue, Parameters);
	}

	UAbilityTask_ApplyRootMotionConstantForce* Motion = UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
		this, NAME_None, Direction, Speed, MotionSeconds, false, nullptr, ERootMotionFinishVelocityMode::ClampVelocity,
		FVector::ZeroVector, Character->GetCharacterMovement()->GetMaxSpeed(), false);
	Motion->ReadyForActivation();
	GetWorld()->GetTimerManager().SetTimer(FinishTimer, this, &ThisClass::Finish, FMath::Max(MotionSeconds, InputWindowSeconds), false);
}

void UArenaGameplayAbility_Mobility::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(FinishTimer);
	}
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
