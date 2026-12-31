// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "GameFramework/ProjectileMovementComponent.h"
#include "ArenaGrenadeMovementComponent.generated.h"

/** A portal consumes the blocking hit without bouncing or stopping the projectile at the entrance. */
UCLASS()
class UArenaGrenadeMovementComponent : public UProjectileMovementComponent
{
	GENERATED_BODY()

public:
	void OnPortalPassed(const FHitResult& Hit);

protected:
	virtual EHandleBlockingHitResult HandleBlockingHit(const FHitResult& Hit, float TimeTick, const FVector& MoveDelta, float& SubTickTimeRemaining) override;

private:
	TWeakObjectPtr<UPrimitiveComponent> PortalTrigger;
};
