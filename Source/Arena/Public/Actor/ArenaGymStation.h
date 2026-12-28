// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "GameFramework/Actor.h"
#include "ArenaGymStation.generated.h"

class AArenaCharacter;
class AArenaGroundAreaEffect;
class ATargetPoint;
class UArenaGroundAreaDefinition;
class UBoxComponent;
class UGameplayEffect;
class UStaticMeshComponent;

UENUM(BlueprintType)
enum class EArenaGymStationKind : uint8
{
	Charge,
	Heal,
	Reset,
	Portal,
	Launch,
	Fire
};

/** Map-authored training interactions. Only the server in Combat Gym may activate them. */
UCLASS()
class ARENA_API AArenaGymStation : public AActor
{
	GENERATED_BODY()

public:
	AArenaGymStation();

	virtual void OnConstruction(const FTransform& Transform) override;

	UPROPERTY(VisibleAnywhere, Category = "Combat Gym")
	TObjectPtr<UBoxComponent> Trigger;

	UPROPERTY(VisibleAnywhere, Category = "Combat Gym")
	TObjectPtr<UStaticMeshComponent> PickupMesh;

	UPROPERTY(EditAnywhere, Category = "Combat Gym")
	EArenaGymStationKind Kind = EArenaGymStationKind::Charge;

	UPROPERTY(EditAnywhere, Category = "Combat Gym", meta = (ClampMin = "1", Units = "cm"))
	FVector TriggerExtent = FVector(66.0, 66.0, 64.0);

	UPROPERTY(EditAnywhere, Category = "Combat Gym", meta = (EditCondition = "Kind == EArenaGymStationKind::Charge", ClampMin = "1"))
	int32 Charge = 5;

	UPROPERTY(EditAnywhere, Category = "Combat Gym", meta = (EditCondition = "Kind == EArenaGymStationKind::Heal"))
	TSubclassOf<UGameplayEffect> HealEffect;

	UPROPERTY(EditAnywhere, Category = "Combat Gym", meta = (ClampMin = "0.1", Units = "s",
		EditCondition = "Kind == EArenaGymStationKind::Charge || Kind == EArenaGymStationKind::Heal"))
	float PickupRespawnTime = 3.0f;

	UPROPERTY(EditInstanceOnly, Category = "Combat Gym", meta = (EditCondition = "Kind == EArenaGymStationKind::Portal"))
	TObjectPtr<ATargetPoint> Destination;

	UPROPERTY(EditAnywhere, Category = "Combat Gym", meta = (EditCondition = "Kind == EArenaGymStationKind::Launch", Units = "cm/s"))
	FVector LaunchVelocity = FVector(2280.0, 0.0, 1550.0);

	UPROPERTY(EditAnywhere, Category = "Combat Gym", meta = (EditCondition = "Kind == EArenaGymStationKind::Fire"))
	TObjectPtr<UArenaGroundAreaDefinition> FireDefinition;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	UFUNCTION()
	void HandleEnter(UPrimitiveComponent* Overlapped, AActor* Other, UPrimitiveComponent* OtherComponent,
		int32 BodyIndex, bool bFromSweep, const FHitResult& Sweep);

	UFUNCTION()
	void HandleExit(UPrimitiveComponent* Overlapped, AActor* Other, UPrimitiveComponent* OtherComponent, int32 BodyIndex);

	void CreateFire();
	void ConsumePickup();
	void RestorePickup();
	void FinishReset(TWeakObjectPtr<AArenaCharacter> Player);

	FTimerHandle PickupTimer;
	TMap<TWeakObjectPtr<AArenaCharacter>, FTimerHandle> PendingResets;
	TWeakObjectPtr<AArenaGroundAreaEffect> Field;
};
