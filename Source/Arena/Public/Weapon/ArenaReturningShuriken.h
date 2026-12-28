// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Weapon/ArenaGrenadeBase.h"
#include "ArenaReturningShuriken.generated.h"

class UArenaShurikenItemInstance;

/** Server-swept primary projectile. Its replicated transform is the only flight simulation on clients. */
UCLASS()
class ARENA_API AArenaReturningShuriken : public AArenaGrenadeBase
{
	GENERATED_BODY()

public:
	AArenaReturningShuriken(const FObjectInitializer& ObjectInitializer);

	/** Expose the sweep velocity to movement replication while the standard movement component is inactive. */
	virtual FVector GetVelocity() const override;

	/** Starts homing from flight or a stuck surface. Only the authority can accept the request. */
	bool RequestRecall();
	bool CanRecall() const { return bRecallEnabled; }
	void SetVolleyOwner(UArenaShurikenItemInstance* Item);
	bool IsReturning() const { return FlightState == EFlightState::Returning; }
	bool IsStuck() const { return FlightState == EFlightState::Stuck; }
	int32 GetRemainingBounces() const { return BouncesRemaining; }

protected:
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	enum class EFlightState : uint8
	{
		Outbound,
		Stuck,
		Returning
	};

	virtual void StartFlight() override;
	virtual void SetGrenadeExplosionTimer_Implementation(float TimeBeforeExplosion) override;

	bool SweepFlight(const FVector& Start, const FVector& End, FHitResult& OutHit);
	void StopOutbound(const FHitResult* Surface);

	/** Length travelled in cm before an unobstructed throw parks in midair. */
	UPROPERTY(EditDefaultsOnly, Category = "Grenade|Recall", meta = (ClampMin = "1.0", Units = "cm"))
	float MaxOutboundDistance = 2500.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Grenade|Recall", meta = (ClampMin = "1.0", Units = "cm/s"))
	float ReturnSpeed = 4000.0f;

	UPROPERTY(EditDefaultsOnly, Category = "Grenade|Recall", meta = (ClampMin = "1.0", Units = "cm"))
	float CatchRadius = 80.0f;

	EFlightState FlightState = EFlightState::Outbound;
	FVector OutboundVelocity = FVector::ZeroVector;
	float DistanceTravelled = 0.0f;
	int32 BouncesRemaining = 0;
	int32 PenetrationsRemaining = 0;
	bool bRecallEnabled = false;
	bool bGrantBonusOnCatch = false;
	bool bCaught = false;
	TWeakObjectPtr<UArenaShurikenItemInstance> VolleyOwner;
	TArray<TWeakObjectPtr<const AActor>> HitActors;
};
