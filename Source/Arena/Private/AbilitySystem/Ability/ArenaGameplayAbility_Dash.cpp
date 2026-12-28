// Copyright Ludens Studio. All Rights Reserved.

#include "AbilitySystem/Ability/ArenaGameplayAbility_Dash.h"

#include "Abilities/Tasks/AbilityTask_WaitInputPress.h"
#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "Character/ArenaCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Inventory/ArenaInventoryItemInstance.h"

bool UArenaGameplayAbility_Dash::CanReturnFromDash(const APawn* Pawn)
{
	const auto* Character = Cast<AArenaCharacter>(Pawn);
	const auto* ASC = IsValid(Character) ? Character->GetArenaAbilitySystemComponent() : nullptr;
	if (!ASC || ASC->GetAvatarActor() != Pawn)
	{
		return false;
	}

	for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
	{
		const auto* Dash = Spec.IsActive() && !Spec.PendingRemove ? Cast<UArenaGameplayAbility_Dash>(Spec.GetPrimaryInstance()) : nullptr;
		if (Dash && Dash->ReturnDeadline > 0.0 && Pawn->GetWorld()->GetTimeSeconds() <= Dash->ReturnDeadline &&
			Dash->ResolveSkill(Spec.Handle, ASC->AbilityActorInfo.Get()))
		{
			return true;
		}
	}
	return false;
}

void UArenaGameplayAbility_Dash::SetReturnDeadline(double Deadline)
{
	if (ReturnDeadline != Deadline)
	{
		ReturnDeadline = Deadline;
		if (UArenaAbilitySystemComponent* ASC = GetArenaAbilitySystemComponentFromActorInfo())
		{
			ASC->OnCombatActionChanged.Broadcast();
		}
	}
}

void UArenaGameplayAbility_Dash::StartSkill(AArenaCharacter* Character, const UArenaInventoryItemInstance& Item)
{
	const FArenaMobilitySettings Settings = *Item.GetSkillSettings<FArenaMobilitySettings>();
	const FVector Facing = Character->GetControlRotation().Vector();
	FVector MoveDirection = Character->GetCharacterMovement()->GetCurrentAcceleration().GetSafeNormal2D();
	if (MoveDirection.IsNearlyZero() || FVector::DotProduct(MoveDirection, Facing.GetSafeNormal2D()) > 0.7f)
	{
		MoveDirection = Facing;
	}
	if (MoveDirection.Z > 0.0f)
	{
		Character->GetCharacterMovement()->SetMovementMode(MOVE_Falling);
	}

	const float Window = Settings.ReturnWindowSeconds;
	StartMotion(Character, MoveDirection, Window);
	WallJumpSpeed = Settings.WallJumpSpeedCmPerSec;
	if (WallJumpSpeed > 0.0f)
	{
		Character->GetCapsuleComponent()->OnComponentHit.AddUniqueDynamic(this, &ThisClass::OnWallHit);
	}
	if (Window > 0.0f)
	{
		Start = Character->GetActorLocation();
		SetReturnDeadline(GetWorld()->GetTimeSeconds() + Window);
		// The input task forwards the second press under this activation's prediction key.
		UAbilityTask_WaitInputPress* Press = UAbilityTask_WaitInputPress::WaitInputPress(this, false);
		Press->OnPress.AddDynamic(this, &ThisClass::OnReturnPressed);
		Press->ReadyForActivation();
	}
}

void UArenaGameplayAbility_Dash::OnReturnPressed(float TimeWaited)
{
	AArenaCharacter* Character = GetArenaCharacterFromActorInfo();
	const bool bInWindow = ReturnDeadline > 0.0 && GetWorld()->GetTimeSeconds() <= ReturnDeadline;
	SetReturnDeadline(0.0);
	if (bInWindow && IsActive() && Character && ResolveSkill(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo()))
	{
		const FVector Destination = Start;
		Finish();
		if (Character->HasAuthority() && Character->TeleportTo(Destination, Character->GetActorRotation()))
		{
			Character->GetCharacterMovement()->StopMovementImmediately();
		}
	}
}

void UArenaGameplayAbility_Dash::OnWallHit(UPrimitiveComponent* HitComponent, AActor* Other, UPrimitiveComponent* OtherComponent,
	FVector NormalImpulse, const FHitResult& Hit)
{
	AArenaCharacter* Character = GetArenaCharacterFromActorInfo();
	if (IsActive() && Character && !Cast<APawn>(Other) && Hit.bBlockingHit && FMath::Abs(Hit.ImpactNormal.Z) < 0.35f &&
		FVector::DotProduct(Direction, Hit.ImpactNormal) < -0.2f && WallJumpSpeed > 0.0f)
	{
		const FVector Velocity = FVector::UpVector * WallJumpSpeed + Hit.ImpactNormal * 180.0f;
		Finish();
		Character->LaunchCharacter(Velocity, true, true);
	}
}

void UArenaGameplayAbility_Dash::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (AArenaCharacter* Character = GetArenaCharacterFromActorInfo())
	{
		Character->GetCapsuleComponent()->OnComponentHit.RemoveDynamic(this, &ThisClass::OnWallHit);
	}
	SetReturnDeadline(0.0);
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
