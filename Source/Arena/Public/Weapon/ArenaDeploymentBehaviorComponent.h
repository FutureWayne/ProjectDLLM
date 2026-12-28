// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Components/ActorComponent.h"
#include "ArenaDeploymentBehaviorComponent.generated.h"

class AAIController;
class AArenaCharacter;
class UArenaDeploymentDefinitionData;
class UArenaGroundAreaDefinition;
class UAbilitySystemComponent;
struct FArenaDeploymentSettings;

/** Server-only controller for a replicated deployment. Payload, targeting and upgrades are snapshotted on cast. */
UCLASS()
class ARENA_API UArenaDeploymentBehaviorComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UArenaDeploymentBehaviorComponent();

	static AActor* Deploy(AArenaCharacter* Caster, const UArenaDeploymentDefinitionData* Data, const FArenaDeploymentSettings& Settings);

	int32 GetDropCount() const { return Drops; }
	bool IsPouncing() const { return bPouncing; }

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

private:
	void Initialize(AArenaCharacter* Caster, const FArenaDeploymentSettings& Settings);
	bool IsEnemy(const ACharacter* Target) const;
	void Pursue();
	void Explode();
	void Fly();
	void SpawnPayload(bool bDetonate);
	void Repel(float Speed);

	UPROPERTY()
	TObjectPtr<const UArenaDeploymentDefinitionData> Definition;

	UPROPERTY()
	TObjectPtr<const UArenaGroundAreaDefinition> Fire;

	TWeakObjectPtr<UAbilitySystemComponent> Source;
	TWeakObjectPtr<AArenaCharacter> Summoner;
	TWeakObjectPtr<AAIController> SpawnedController;
	TWeakObjectPtr<ACharacter> Chasing;
	FVector Start = FVector::ZeroVector;
	FVector End = FVector::ZeroVector;
	double StartTime = 0.0;
	float AmbushRadius = 0.0f;
	int32 Drops = 0;
	int32 TurnAfter = 0;
	bool bPouncing = false;
	bool bFollow = false;
	bool bTargeted = false;
	FTimerHandle PursuitTimer;
	FTimerHandle DetonationTimer;
};
