// Copyright Ludens Studio. All Rights Reserved.

#include "Weapon/ArenaGrenadeMovementComponent.h"

#include "Components/PrimitiveComponent.h"

void UArenaGrenadeMovementComponent::OnPortalPassed(const FHitResult& Hit)
{
	PortalTrigger = Hit.GetComponent();
	UpdateComponentVelocity();
}

UProjectileMovementComponent::EHandleBlockingHitResult UArenaGrenadeMovementComponent::HandleBlockingHit(
	const FHitResult& Hit, float TimeTick, const FVector& MoveDelta, float& SubTickTimeRemaining)
{
	// NotifyHit runs inside the movement sweep. Continue its unspent time at the exit.
	const bool bPassedPortal = PortalTrigger.IsValid() && PortalTrigger == Hit.Component;
	PortalTrigger.Reset();
	if (bPassedPortal)
	{
		bIsSliding = false;
		return EHandleBlockingHitResult::AdvanceNextSubstep;
	}
	return Super::HandleBlockingHit(Hit, TimeTick, MoveDelta, SubTickTimeRemaining);
}
