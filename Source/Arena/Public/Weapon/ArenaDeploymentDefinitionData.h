// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "ArenaGameplayTags.h"
#include "ArenaDeploymentDefinitionData.generated.h"

ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_DeployPolicy_Actor);
ARENA_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(TAG_DeployPolicy_Character);

class UArenaGrenadeDefinitionData;

UENUM(BlueprintType)
enum class EArenaDeploymentBehavior : uint8
{
	Blueprint,
	Pursuit,
	Bombardment,
	Barrier
};

UCLASS()
class ARENA_API UArenaDeploymentDefinitionData : public UDataAsset
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Behavior")
	FVector DeployLocationOffset = FVector::ZeroVector;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Behavior")
	FRotator DeployRotationOffset = FRotator::ZeroRotator;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Behavior")
	FVector DeployScaleOffset = FVector::OneVector;
	
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Behavior")
	TSubclassOf<AActor> DeployActor = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Behavior")
	TSubclassOf<AController> DeployActorController = nullptr;
	
	/** Blueprint keeps the existing deployment graph. Other policies are run by the server for the match skill. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deployment")
	EArenaDeploymentBehavior Behavior = EArenaDeploymentBehavior::Blueprint;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deployment", meta = (ClampMin = "0.1"))
	float LifetimeSeconds = 6.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deployment", meta = (ClampMin = "0"))
	float TravelSpeed = 600.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deployment")
	TObjectPtr<UArenaGrenadeDefinitionData> Payload;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deployment|Pursuit", meta = (ClampMin = "1"))
	float PounceDistance = 420.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deployment|Pursuit", meta = (ClampMin = "0.05"))
	float PounceSeconds = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deployment|Bombardment", meta = (ClampMin = "0.01"))
	float DropInterval = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deployment|Bombardment", meta = (ClampMin = "1", ClampMax = "64"))
	int32 DropCount = 6;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deployment|Bombardment", meta = (ClampMin = "0"))
	float TargetRange = 3500.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Deployment|Barrier", meta = (ClampMin = "1.0"))
	float BarrierRadius = 330.0f;

	bool SupportsDeploymentAbility() const;

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(class FDataValidationContext& Context) const override;
#endif
};
