// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "GameplayTagContainer.h"
#include "Engine/DataAsset.h"
#include "ArenaGameplayTags.h"
#include "ArenaGrenadeDefinitionData.generated.h"

class UArenaGrenadeDefinitionData;
class UArenaGroundAreaDefinition;
class AArenaEffectActor;
class UArenaEffectActorDefinition;
class UNiagaraSystem;
class AArenaGrenadeBase;
class UGameplayEffect;
class USoundBase;
class UAnimMontage;

ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_DetonationPolicy_OnImpact);
ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_DetonationPolicy_OnHitValidTarget);
ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_DetonationPolicy_OnHitHorizontal);

ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_GrenadeSlot_1);
ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_GrenadeSlot_2);
ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_GrenadeSlot_3);

UENUM(BlueprintType)
enum class EArenaGrenadeDamagePolicy : uint8
{
	Unrestricted,
	Enemies,
	EnemiesAndSelf
};

UENUM(BlueprintType)
enum class ESpawnPolicy : uint8
{
	SpawnOnHit,
	SpawnOnDetonation,
	DoNotSpawn
};

USTRUCT(BlueprintType)
struct FEffectActorSpawnData
{
	GENERATED_BODY();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EffectActor")
	ESpawnPolicy SpawnPolicy = ESpawnPolicy::DoNotSpawn;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EffectActor")
	TSubclassOf<AArenaEffectActor> EffectActorClass = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EffectActor")
	TObjectPtr<UArenaEffectActorDefinition> EffectDefinition = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EffectActor", meta = (ClampMin = "0", ClampMax = "64"))
	int32 SpawnCount = 1;

	/** Horizontal distribution radius for multiple area patches, independent of each patch's size. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "EffectActor", meta = (ClampMin = "0"))
	float SpawnRadius = 0.f;
};

USTRUCT(BlueprintType)
struct FSecondaryGrenadeSpawnData
{
	GENERATED_BODY();

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SecondaryGrenade")
	ESpawnPolicy SpawnPolicy = ESpawnPolicy::DoNotSpawn;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SecondaryGrenade")
	TObjectPtr<UArenaGrenadeDefinitionData> GrenadeDefinitionData = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "SecondaryGrenade")
	int32 SpawnCount = 1;
};

/** Complete contact and return behavior for one shuriken definition. */
USTRUCT(BlueprintType)
struct ARENA_API FArenaShurikenSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shuriken", meta = (ClampMin = "0", ClampMax = "16"))
	int32 BounceLimit = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shuriken", meta = (ClampMin = "0", ClampMax = "64"))
	int32 PierceEnemies = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shuriken")
	bool bManualRecall = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Shuriken", meta = (EditCondition = "bManualRecall"))
	bool bCatchBonus = false;
};

/** Authored on the projectile, so a child or a previously thrown grenade needs no player build. */
USTRUCT(BlueprintType)
struct ARENA_API FArenaTacticalGrenadeSettings
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tactical")
	bool bSuspend = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tactical", meta = (EditCondition = "bSuspend"))
	bool bRemoteDetonation = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tactical", meta = (ClampMin = "0", EditCondition = "bSuspend"))
	float PullRadiusCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tactical")
	bool bStopOnGround = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tactical", meta = (ClampMin = "0", EditCondition = "bStopOnGround"))
	float SensorRadiusCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tactical", meta = (ClampMin = "0", ClampMax = "3000", EditCondition = "bStopOnGround"))
	float TripwireLengthCm = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tactical")
	TObjectPtr<UArenaGroundAreaDefinition> GroundArea;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tactical", meta = (ClampMin = "0", ClampMax = "16"))
	int32 SubmunitionCount = 0;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Tactical", meta = (EditCondition = "SubmunitionCount > 0"))
	TObjectPtr<UArenaGrenadeDefinitionData> Submunition;
};

UCLASS()
class ARENA_API UArenaGrenadeDefinitionData : public UDataAsset
{
	GENERATED_BODY()

public:
	UArenaGrenadeDefinitionData(const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get());

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Projectile")
	float ProjectileSpeed = 2500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Projectile")
	bool bShouldBounce = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Projectile")
	float GravityScale = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Projectile")
	float Bounciness = 0.3f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Projectile")
	float Friction = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Projectile")
	float MinFrictionFraction = 0.8f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Cosmetic")
	TObjectPtr<UNiagaraSystem> TrailEffect = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Cosmetic")
	TObjectPtr<USoundBase> GrenadeImpactSound = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Cosmetic")
	FGameplayTag ExplosionCueTag = FGameplayTag::EmptyTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Cosmetic")
	TObjectPtr<UAnimMontage> ThrowMontage = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Cosmetic")
	TSubclassOf<AActor> CosmeticActorClass = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Behavior")
	int32 BurstFireCount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Behavior")
	int32 SpreadFireCount = 1;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Behavior")
	float GrenadeAbilityCooldownTime = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Behavior", meta = (Categories = "GrenadeSlot"))
	FGameplayTag GrenadeSlotCooldownTag = FGameplayTag::EmptyTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Behavior")
	float TimeBeforeExplosion = 3.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Behavior")
	float DetonationRadius = 450.0f;

	/** Applies to direct hits and the explosion. Existing definitions keep their effect's original targeting rules. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Behavior")
	EArenaGrenadeDamagePolicy DamagePolicy = EArenaGrenadeDamagePolicy::Unrestricted;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Behavior")
	TSubclassOf<UGameplayEffect> ExplosionGameplayEffect = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Behavior")
	TSubclassOf<UGameplayEffect> DirectHitGameplayEffect = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Behavior", meta = (Categories = "DetonationPolicy"))
	FGameplayTagContainer ImpactDetonationPolicy;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Shuriken")
	FArenaShurikenSettings Shuriken;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Tactical")
	FArenaTacticalGrenadeSettings Tactical;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Effect")
	TArray<FEffectActorSpawnData> EffectActorsToSpawn;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|Effect")
	TArray<FSecondaryGrenadeSpawnData> SecondaryGrenadesToSpawn;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Grenade|GrenadeClass", meta = (ToolTip = "Use B_GrenadeBase if no special function required"))
	TSubclassOf<AArenaGrenadeBase> GrenadeClass = nullptr;

	/** Standalone projectiles (including payloads) do not require a player slot. */
	bool HasSpawnableClass() const;

	/** Player equipment requires a complete throw configuration for the given cooldown slot. */
	bool IsUsableForSlot(FGameplayTag CooldownSlot) const;
	bool CanReplace(const UArenaGrenadeDefinitionData* Base) const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif

private:
	bool HasValidThrowSettings() const;
};
