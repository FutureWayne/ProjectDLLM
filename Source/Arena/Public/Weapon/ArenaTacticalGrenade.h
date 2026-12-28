// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Weapon/ArenaGrenadeBase.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"
#include "ArenaTacticalGrenade.generated.h"

class UArenaGameplayAbility_GrenadeFire;
class UArenaTacticalGrenadeItemInstance;

UENUM()
enum class EArenaTacticalAction : uint8
{
	Throw,
	Suspend,
	Detonate,
	Wait
};

/** An independent fuse, an optional in-flight action and one ground sensor per server projectile. */
UCLASS(Blueprintable)
class ARENA_API AArenaTacticalGrenade : public AArenaGrenadeBase
{
	GENERATED_BODY()

public:
	AArenaTacticalGrenade(const FObjectInitializer& ObjectInitializer);

	bool Kick(const FVector& Velocity);
	bool CanDetonateRemotely() const { return bSuspended && Tactical.bRemoteDetonation; }
	bool IsGrounded() const { return bGrounded; }
	bool IsSuspended() const { return bSuspended; }
	bool IsAlarmed() const { return bAlarmed; }
	float GetWireSpan() const { return FVector::Distance(WireStart, WireEnd); }

protected:
	virtual void BeginPlay() override;
	virtual void StartFlight() override;
	virtual void SetGrenadeExplosionTimer_Implementation(float TimeBeforeExplosion) override;
	virtual void PostDetonation_Implementation() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	friend class UArenaGameplayAbility_GrenadeFire;
	friend class UArenaTacticalGrenadeItemInstance;

	EArenaTacticalAction GetAvailableAction() const;
	void ExecuteAction(EArenaTacticalAction Action);
	void NotifyActionChanged();

	TWeakObjectPtr<UArenaTacticalGrenadeItemInstance> ControlItem;

	UFUNCTION()
	void OnBounce(const FHitResult& Hit, const FVector& ImpactVelocity);

	UFUNCTION()
	void OnStop(const FHitResult& Hit);

	void Halt();
	void PullEnemies();
	void Arm();
	void CheckSensors();
	void Disarm();
	void SpawnArea() const;
	void Split() const;
	bool IsEnemy(const ACharacter* Target) const;
	bool IsNearGround() const;

	UPROPERTY(EditDefaultsOnly, Category = "Grenade|Suspension", meta = (ClampMin = "0.01"))
	float PullDelay = 0.5f;

	UPROPERTY(EditDefaultsOnly, Category = "Grenade|Suspension", meta = (ClampMin = "1.0"))
	float PullSpeed = 900.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Grenade|Trap", meta = (ClampMin = "0.01"))
	float AlarmDelay = 0.4f;

	UPROPERTY(EditDefaultsOnly, Category = "Grenade|Trap", meta = (ClampMin = "1.0"))
	float FireStripHalfWidth = 70.0f;

	/** Replicated indicator authored for a unit-length span along local X. */
	UPROPERTY(EditDefaultsOnly, Category = "Grenade|Trap")
	TSubclassOf<AActor> WireClass;

	UPROPERTY(EditDefaultsOnly, Category = "Grenade|Trap")
	TSubclassOf<AActor> AlarmClass;

	UPROPERTY()
	FArenaTacticalGrenadeSettings Tactical;

	TWeakObjectPtr<AActor> Wire;
	TWeakObjectPtr<AActor> Alarm;
	FTimerHandle SensorTimer;
	FTimerHandle AlarmTimer;
	FTimerHandle PullTimer;
	FVector WireStart = FVector::ZeroVector;
	FVector WireEnd = FVector::ZeroVector;
	FVector AlertLocation = FVector::ZeroVector;
	FVector Lateral = FVector::RightVector;
	bool bSuspended = false;
	bool bGrounded = false;
	bool bAlarmed = false;
};
