// Copyright Ludens Studio. All Rights Reserved.

#include "Weapon/ArenaGrenadeDefinitionData.h"

#include "Animation/AnimMontage.h"
#include "Actor/ArenaGroundAreaDefinition.h"
#include "Weapon/ArenaGrenadeBase.h"
#include "Weapon/ArenaReturningShuriken.h"
#include "Weapon/ArenaTacticalGrenade.h"
#include "Actor/ArenaEffectActor.h"

#if WITH_EDITOR
#include "Misc/DataValidation.h"
#include "GameplayEffect.h"
#endif

UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_DetonationPolicy_OnImpact, "DetonationPolicy.OnImpact", "Detonate on impact.");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_DetonationPolicy_OnHitValidTarget, "DetonationPolicy.OnHitValidTarget", "Detonate when hit a target with valid ASC");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_DetonationPolicy_OnHitHorizontal, "DetonationPolicy.OnHitHorizontal", "Detonate when hit a horizontal surface.");

UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_GrenadeSlot_1, "GrenadeSlot.Slot1", "Tag used to destinguish grenade ability cooldowns");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_GrenadeSlot_2, "GrenadeSlot.Slot2", "Tag used to destinguish grenade ability cooldowns");
UE_DEFINE_GAMEPLAY_TAG_COMMENT(TAG_GrenadeSlot_3, "GrenadeSlot.Slot3", "Tag used to destinguish grenade ability cooldowns");

UArenaGrenadeDefinitionData::UArenaGrenadeDefinitionData(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
}

bool UArenaGrenadeDefinitionData::HasSpawnableClass() const
{
	return IsValid(GrenadeClass.Get()) && !GrenadeClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists);
}

bool UArenaGrenadeDefinitionData::HasValidThrowSettings() const
{
	if (!HasSpawnableClass() || !GrenadeSlotCooldownTag.IsValid() ||
		!FMath::IsFinite(ProjectileSpeed) || ProjectileSpeed <= 0.0f || !FMath::IsFinite(GravityScale) ||
		!FMath::IsFinite(Bounciness) || !FMath::IsFinite(Friction) || !FMath::IsFinite(MinFrictionFraction) ||
		!FMath::IsFinite(GrenadeAbilityCooldownTime) || GrenadeAbilityCooldownTime <= 0.0f ||
		!FMath::IsFinite(DetonationRadius) || DetonationRadius <= 0.0f || !FMath::IsFinite(TimeBeforeExplosion) ||
		BurstFireCount <= 0 || BurstFireCount > 16 || SpreadFireCount <= 0 || SpreadFireCount > 16 ||
		Shuriken.BounceLimit < 0 || Shuriken.BounceLimit > 16 || Shuriken.PierceEnemies < 0 || Shuriken.PierceEnemies > 64 ||
		(Shuriken.bCatchBonus && !Shuriken.bManualRecall))
	{
		return false;
	}

	if (!FMath::IsFinite(Tactical.PullRadiusCm) || Tactical.PullRadiusCm < 0.0f ||
		!FMath::IsFinite(Tactical.SensorRadiusCm) || Tactical.SensorRadiusCm < 0.0f ||
		!FMath::IsFinite(Tactical.TripwireLengthCm) || Tactical.TripwireLengthCm < 0.0f || Tactical.TripwireLengthCm > 3000.0f ||
		((Tactical.bRemoteDetonation || Tactical.PullRadiusCm > 0.0f) && !Tactical.bSuspend) ||
		((Tactical.SensorRadiusCm > 0.0f || Tactical.TripwireLengthCm > 0.0f) && !Tactical.bStopOnGround) ||
		(Tactical.GroundArea && !IsValid(Tactical.GroundArea)) ||
		Tactical.SubmunitionCount < 0 || Tactical.SubmunitionCount > 16)
	{
		return false;
	}

	for (const FEffectActorSpawnData& Spawn : EffectActorsToSpawn)
	{
		if (Spawn.SpawnPolicy != ESpawnPolicy::DoNotSpawn && (!IsValid(Spawn.EffectActorClass.Get()) ||
			Spawn.EffectActorClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists) ||
			Spawn.SpawnCount < 0 || Spawn.SpawnCount > 64 || !FMath::IsFinite(Spawn.SpawnRadius) || Spawn.SpawnRadius < 0.0f))
		{
			return false;
		}
	}
	for (const FSecondaryGrenadeSpawnData& Spawn : SecondaryGrenadesToSpawn)
	{
		if (Spawn.SpawnPolicy != ESpawnPolicy::DoNotSpawn && (!IsValid(Spawn.GrenadeDefinitionData) ||
			Spawn.GrenadeDefinitionData == this || !Spawn.GrenadeDefinitionData->HasSpawnableClass() || Spawn.SpawnCount < 0))
		{
			return false;
		}
	}

	const UArenaGrenadeDefinitionData* Child = Tactical.Submunition;
	return Tactical.SubmunitionCount == 0 ? Child == nullptr :
		IsValid(Child) && Child != this && Child->HasSpawnableClass() &&
		FMath::IsFinite(Child->ProjectileSpeed) && Child->ProjectileSpeed > 0.0f &&
		FMath::IsFinite(Child->DetonationRadius) && Child->DetonationRadius > 0.0f &&
		!Child->Tactical.Submunition && Child->Tactical.SubmunitionCount == 0;
}

bool UArenaGrenadeDefinitionData::IsUsableForSlot(FGameplayTag CooldownSlot) const
{
	if (GrenadeSlotCooldownTag != CooldownSlot || !HasValidThrowSettings())
	{
		return false;
	}
	if (CooldownSlot == TAG_GrenadeSlot_1)
	{
		return GrenadeClass->IsChildOf(AArenaReturningShuriken::StaticClass());
	}
	return CooldownSlot == TAG_GrenadeSlot_2 && GrenadeClass->IsChildOf(AArenaTacticalGrenade::StaticClass()) &&
		IsValid(ThrowMontage) && TimeBeforeExplosion > 0.0f;
}

bool UArenaGrenadeDefinitionData::CanReplace(const UArenaGrenadeDefinitionData* Base) const
{
	if (!IsValid(Base) || !Base->HasSpawnableClass() || Base->GrenadeSlotCooldownTag != GrenadeSlotCooldownTag)
	{
		return false;
	}
	if (Base->GrenadeClass->IsChildOf(AArenaReturningShuriken::StaticClass()))
	{
		return IsUsableForSlot(TAG_GrenadeSlot_1);
	}
	if (Base->GrenadeClass->IsChildOf(AArenaTacticalGrenade::StaticClass()))
	{
		return IsUsableForSlot(TAG_GrenadeSlot_2);
	}

	// Other projectile families can use their own definition without adopting either specialized control scheme.
	return GrenadeClass == Base->GrenadeClass && HasValidThrowSettings();
}

#if WITH_EDITOR
EDataValidationResult UArenaGrenadeDefinitionData::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);

	if (!HasSpawnableClass())
	{
		Context.AddError(NSLOCTEXT("Arena", "GrenadeClassNotSet", "Grenade class is missing or cannot be spawned."));
		Result = EDataValidationResult::Invalid;
	}

	if (GrenadeSlotCooldownTag == FGameplayTag::EmptyTag)
	{
		Context.AddError(NSLOCTEXT("Arena", "GrenadeSlotCooldownTagNotSet", "Grenade slot cooldown tag is not set."));
		Result = EDataValidationResult::Invalid;
	}

	if (Shuriken.bCatchBonus && !Shuriken.bManualRecall)
	{
		Context.AddError(NSLOCTEXT("Arena", "InvalidCatchBonus", "Catch bonus requires manual recall."));
		Result = EDataValidationResult::Invalid;
	}
	if ((Tactical.bRemoteDetonation || Tactical.PullRadiusCm > 0.0f) && !Tactical.bSuspend)
	{
		Context.AddError(NSLOCTEXT("Arena", "InvalidSuspension", "Remote detonation and pull require suspension."));
		Result = EDataValidationResult::Invalid;
	}
	if ((Tactical.SensorRadiusCm > 0.0f || Tactical.TripwireLengthCm > 0.0f) && !Tactical.bStopOnGround)
	{
		Context.AddError(NSLOCTEXT("Arena", "InvalidTripwire", "Sensors and tripwires require ground placement."));
		Result = EDataValidationResult::Invalid;
	}
	const UArenaGrenadeDefinitionData* Child = Tactical.Submunition;
	if ((Tactical.SubmunitionCount > 0) != (Child != nullptr) ||
		(Child && (Child == this || Child->Tactical.Submunition || Child->Tactical.SubmunitionCount != 0)))
	{
		Context.AddError(NSLOCTEXT("Arena", "InvalidChildGrenade", "A split requires a positive count and a separate projectile that cannot split."));
		Result = EDataValidationResult::Invalid;
	}

	for (const FEffectActorSpawnData& Spawn : EffectActorsToSpawn)
	{
		if (Spawn.SpawnPolicy != ESpawnPolicy::DoNotSpawn &&
			(!Spawn.EffectActorClass || Spawn.SpawnCount < 0 || Spawn.SpawnCount > 64 || Spawn.SpawnRadius < 0.f))
		{
			Context.AddError(NSLOCTEXT("Arena", "EffectSpawnInvalid", "Effect spawn requires an actor class, a count between 0 and 64, and a non-negative spawn radius."));
			Result = EDataValidationResult::Invalid;
		}
	}

	return Result;
}
#endif
