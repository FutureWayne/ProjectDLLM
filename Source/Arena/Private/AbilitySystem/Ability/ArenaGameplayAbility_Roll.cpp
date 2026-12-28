// Copyright Ludens Studio. All Rights Reserved.

#include "AbilitySystem/Ability/ArenaGameplayAbility_Roll.h"

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "Character/ArenaCharacter.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameplayEffect.h"
#include "Inventory/ArenaInventoryItemInstance.h"
#include "TimerManager.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"
#include "Weapon/ArenaTacticalGrenade.h"

bool UArenaGameplayAbility_Roll::CanUseSkill(const AArenaCharacter* Character, const UArenaInventoryItemInstance& Item) const
{
	return Super::CanUseSkill(Character, Item) && Character->GetCharacterMovement()->IsMovingOnGround();
}

void UArenaGameplayAbility_Roll::StartSkill(AArenaCharacter* Character, const UArenaInventoryItemInstance& Item)
{
	const FArenaMobilitySettings Settings = *Item.GetSkillSettings<FArenaMobilitySettings>();
	const FVector Input = Character->GetCharacterMovement()->GetCurrentAcceleration().GetSafeNormal2D();
	StartMotion(Character, Input.IsNearlyZero() ? Character->GetControlRotation().Vector().GetSafeNormal2D() : Input);
	if (ImmunityEffect && Character->HasAuthority())
	{
		ApplyGameplayEffectSpecToOwner(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(),
			MakeOutgoingGameplayEffectSpec(ImmunityEffect, GetAbilityLevel()));
	}
	if (Settings.bRefreshPrimary)
	{
		if (Character->HasAuthority())
		{
			Character->GetArenaAbilitySystemComponent()->RemoveActiveEffectsWithGrantedTags(FGameplayTagContainer(TAG_GrenadeSlot_1));
		}
		NotifyCooldown(Character, TAG_GrenadeSlot_1, 0.0f);
	}

	KickSpeed = Settings.KickSpeedCmPerSec;
	if (Character->HasAuthority() && KickSpeed > 0.0f)
	{
		GetWorld()->GetTimerManager().SetTimer(KickTimer, this, &ThisClass::KickGrenades, 0.025f, true, 0.0f);
	}
}

void UArenaGameplayAbility_Roll::KickGrenades()
{
	AArenaCharacter* Character = GetArenaCharacterFromActorInfo();
	if (!Character || !Character->HasAuthority() || !IsActive())
	{
		return;
	}
	const FVector Feet = Character->GetActorLocation() - FVector::UpVector * Character->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	for (TActorIterator<AArenaTacticalGrenade> It(GetWorld()); It; ++It)
	{
		AArenaTacticalGrenade* Grenade = *It;
		if (!Kicked.Contains(Grenade) && FVector::DistSquared(Feet, Grenade->GetActorLocation()) < FMath::Square(85.0f) &&
			Grenade->Kick((Direction + FVector::UpVector * 0.35f).GetSafeNormal() * KickSpeed))
		{
			Kicked.Add(Grenade);
		}
	}
}

void UArenaGameplayAbility_Roll::EndAbility(FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(KickTimer);
	}
	Kicked.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
