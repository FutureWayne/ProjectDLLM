// Copyright Ludens Studio. All Rights Reserved.

#include "Weapon/ArenaReturningShuriken.h"

#include "AbilitySystemComponent.h"
#include "Character/ArenaHealthComponent.h"
#include "CollisionQueryParams.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "Teams/ArenaTeamSubsystem.h"
#include "Inventory/ArenaShurikenItemInstance.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

AArenaReturningShuriken::AArenaReturningShuriken(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;

	// Only the explicit server sweep can resolve hits. In particular, a blocking
	// capsule must not invoke the normal grenade's impact or stop its movement.
	CollisionComponent->SetBoxExtent(FVector(8.0f));
	CollisionComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	ProjectileMovementComponent->bAutoActivate = false;
}

void AArenaReturningShuriken::StartFlight()
{
	// UMovementComponent::Deactivate stops movement and clears the launch velocity.
	OutboundVelocity = ProjectileMovementComponent->Velocity;
	ProjectileMovementComponent->Deactivate();
	if (!HasAuthority())
	{
		return;
	}

	APawn* Thrower = GetInstigator();
	const UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Thrower);
	if (!IsValid(Thrower) || (Health && Health->IsDeadOrDying()))
	{
		Destroy();
		return;
	}

	const FArenaShurikenSettings& Settings = GetGrenadeDefinitionData()->Shuriken;
	bRecallEnabled = Settings.bManualRecall;
	bGrantBonusOnCatch = Settings.bCatchBonus;
	BouncesRemaining = FMath::Clamp(Settings.BounceLimit, 0, 16);
	PenetrationsRemaining = FMath::Clamp(Settings.PierceEnemies, 0, 64);
	if (bRecallEnabled && PenetrationsRemaining > 0)
	{
		PenetrationsRemaining = MAX_int32;
	}
	if (!bRecallEnabled)
	{
		SetLifeSpan(8.0f);
	}

	SetActorTickEnabled(true);
}

void AArenaReturningShuriken::SetGrenadeExplosionTimer_Implementation(float TimeBeforeExplosion)
{
	// A lodged blade remains available for manual recall even after the slot cooldown.
}

void AArenaReturningShuriken::SetVolleyOwner(UArenaShurikenItemInstance* Item)
{
	VolleyOwner = Item;
}

bool AArenaReturningShuriken::RequestRecall()
{
	if (!HasAuthority() || !bRecallEnabled || FlightState == EFlightState::Returning || !IsValid(GetInstigator()) || IsActorBeingDestroyed())
	{
		return false;
	}

	DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
	FlightState = EFlightState::Returning;
	HitActors.Reset();
	SetActorTickEnabled(true);
	ForceNetUpdate();
	return true;
}

void AArenaReturningShuriken::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	APawn* Thrower = GetInstigator();
	if (!HasAuthority() || FlightState == EFlightState::Stuck)
	{
		return;
	}
	// Only a recall volley belongs to the current life. Other throws keep flying after death.
	const bool bReturning = FlightState == EFlightState::Returning;
	if ((bRecallEnabled || bReturning) && !IsValid(Thrower))
	{
		Destroy();
		return;
	}

	const FVector Start = GetActorLocation();
	FVector Delta;
	bool bReachedLimit = false;
	if (bReturning)
	{
		// Re-aim every frame and clamp the final segment so even a long frame cannot overshoot.
		const FVector ToThrower = Thrower->GetActorLocation() - Start;
		Delta = ToThrower.GetClampedToMaxSize(ReturnSpeed * DeltaSeconds);
	}
	else
	{
		const FVector Gravity(0.0, 0.0, GetWorld()->GetGravityZ() * GetGrenadeDefinitionData()->GravityScale);
		Delta = (OutboundVelocity + Gravity * (0.5f * DeltaSeconds)) * DeltaSeconds;
		OutboundVelocity += Gravity * DeltaSeconds;
		if (bRecallEnabled)
		{
			const float Remaining = FMath::Max(0.0f, MaxOutboundDistance - DistanceTravelled);
			bReachedLimit = Delta.SizeSquared() >= FMath::Square(Remaining);
			Delta = Delta.GetClampedToMaxSize(Remaining);
		}
	}

	const FVector End = Start + Delta;
	FHitResult Hit;
	const bool bBlocked = SweepFlight(Start, End, Hit);
	if (IsActorBeingDestroyed())
	{
		return;
	}

	if (bRecallEnabled && !bReturning)
	{
		// Neither the jump between gates nor the unused part of the sweep consumes throw range.
		DistanceTravelled += Delta.Size() * (bBlocked ? Hit.Time : 1.0f);
	}

	if (bBlocked)
	{
		if (!bReturning && TryTraversePortal(Hit, OutboundVelocity))
		{
			return;
		}

		// Stay just clear of the surface so the first returning sweep can move away from it.
		SetActorLocation(Hit.Location + Hit.Normal * (Hit.PenetrationDepth + 1.0f));
		const bool bCharacterHit = Cast<ACharacter>(Hit.GetActor()) != nullptr;
		if (bReturning && bCharacterHit)
		{
			Destroy();
		}
		else if (bReturning)
		{
			RecordSurfaceHit(Hit);
			Detonate();
		}
		else if (bRecallEnabled)
		{
			StopOutbound(bCharacterHit ? nullptr : &Hit);
		}
		else if (!bCharacterHit && BouncesRemaining > 0)
		{
			--BouncesRemaining;
			OutboundVelocity = OutboundVelocity.MirrorByVector(Hit.Normal);
			SetActorRotation(OutboundVelocity.Rotation());
			ForceNetUpdate();
		}
		else
		{
			RecordSurfaceHit(Hit);
			Detonate();
		}
		return;
	}

	SetActorLocation(End);
	if (bReturning && FVector::DistSquared(End, Thrower->GetActorLocation()) <= FMath::Square(CatchRadius))
	{
		// A thin wall inside the catch radius must still intercept the next step.
		FCollisionQueryParams Params(SCENE_QUERY_STAT(ShurikenCatch), false, Thrower);
		Params.AddIgnoredActors(HitActors);
		if (!GetWorld()->LineTraceTestByChannel(End, Thrower->GetActorLocation(), ECC_GameTraceChannel1, Params))
		{
			bCaught = true;
			Destroy();
		}
	}
	else if (bReachedLimit)
	{
		StopOutbound(nullptr);
	}
}

bool AArenaReturningShuriken::SweepFlight(const FVector& Start, const FVector& End, FHitResult& OutHit)
{
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ReturningShuriken), false, this);
	Params.AddIgnoredActor(GetInstigator());
	Params.AddIgnoredActors(HitActors);
	const FCollisionShape Shape = FCollisionShape::MakeSphere(CollisionComponent->GetScaledBoxExtent().GetMin());

	// A single sweep stops at the first blocking hit, including a character's capsule.
	// Repeat only after piercing a new character, never past the first solid surface.
	while (GetWorld()->SweepSingleByChannel(OutHit, Start, End, FQuat::Identity, ECC_GameTraceChannel1, Shape, Params))
	{
		ACharacter* Target = Cast<ACharacter>(OutHit.GetActor());
		if (!Target)
		{
			return true;
		}

		Params.AddIgnoredActor(Target);
		HitActors.Add(Target);
		const UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Target);
		if (Health && (Health->IsDeadOrDying() || Health->GetHealth() <= 0.0f))
		{
			continue;
		}
		const UArenaTeamSubsystem* Teams = GetWorld()->GetSubsystem<UArenaTeamSubsystem>();
		// Match the damage check even after the old pawn has lost its team.
		const UAbilitySystemComponent* Source = GetSourceAbilitySystem();
		const AActor* SourceOwner = Source ? Source->GetOwnerActor() : nullptr;
		if (Teams && Teams->CanCauseDamage(SourceOwner ? SourceOwner : GetInstigator(), Target, false))
		{
			const bool bCanPierce = PenetrationsRemaining > 0;
			// A blade strike is a direct hit. Its definition chooses ordinary contact damage or a lethal strike.
			ApplyDamageToTarget(Target, OutHit, true);
			if (IsActorBeingDestroyed())
			{
				return false;
			}
			if (!bCanPierce)
			{
				return true;
			}
			--PenetrationsRemaining;
		}
	}

	return false;
}

void AArenaReturningShuriken::StopOutbound(const FHitResult* Surface)
{
	FlightState = EFlightState::Stuck;
	SetActorTickEnabled(false);
	if (Surface && Surface->GetComponent() && Surface->GetComponent()->Mobility == EComponentMobility::Movable)
	{
		AttachToComponent(Surface->GetComponent(), FAttachmentTransformRules::KeepWorldTransform, Surface->BoneName);
	}
	ForceNetUpdate();
}

void AArenaReturningShuriken::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (ACharacter* Thrower = Cast<ACharacter>(GetInstigator()))
	{
		Thrower->GetCapsuleComponent()->IgnoreActorWhenMoving(this, false);
	}
	if (UArenaShurikenItemInstance* Item = VolleyOwner.Get())
	{
		Item->ReleaseShuriken(this, bCaught && bGrantBonusOnCatch);
	}

	if (HasAuthority() && IsValid(SpawnedCosmeticActor))
	{
		SpawnedCosmeticActor->Destroy();
	}
	Super::EndPlay(EndPlayReason);
}

FVector AArenaReturningShuriken::GetVelocity() const
{
	if (!HasAuthority())
	{
		// Attached actors replicate their attachment instead of a fresh movement sample.
		return GetAttachParentActor() ? FVector::ZeroVector : GetReplicatedMovement().LinearVelocity;
	}

	if (FlightState == EFlightState::Outbound)
	{
		return OutboundVelocity;
	}
	if (FlightState == EFlightState::Returning && IsValid(GetInstigator()))
	{
		return (GetInstigator()->GetActorLocation() - GetActorLocation()).GetSafeNormal() * ReturnSpeed;
	}
	return FVector::ZeroVector;
}
