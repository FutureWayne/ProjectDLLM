// Copyright Ludens Studio. All Rights Reserved.

#include "Weapon/ArenaTacticalGrenade.h"

#include "AbilitySystemComponent.h"
#include "Inventory/ArenaTacticalGrenadeItemInstance.h"
#include "Actor/ArenaGroundAreaEffect.h"
#include "Actor/ArenaGroundAreaTrace.h"
#include "Character/ArenaHealthComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "System/ArenaSystemStatics.h"
#include "Teams/ArenaTeamSubsystem.h"
#include "TimerManager.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

AArenaTacticalGrenade::AArenaTacticalGrenade(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	CollisionComponent->SetBoxExtent(FVector(10.0f));
}

void AArenaTacticalGrenade::BeginPlay()
{
	Super::BeginPlay();

	// Proxies created after launch never receive the multicast that starts flight.
	if (!HasAuthority())
	{
		ProjectileMovementComponent->Deactivate();
		CollisionComponent->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void AArenaTacticalGrenade::StartFlight()
{
	if (!HasAuthority())
	{
		return;
	}
	Super::StartFlight();
	Lateral = GetActorRightVector().GetSafeNormal2D();
	Tactical = GetGrenadeDefinitionData()->Tactical;
	ProjectileMovementComponent->OnProjectileBounce.AddUniqueDynamic(this, &ThisClass::OnBounce);
	ProjectileMovementComponent->OnProjectileStop.AddUniqueDynamic(this, &ThisClass::OnStop);
}

void AArenaTacticalGrenade::SetGrenadeExplosionTimer_Implementation(float TimeBeforeExplosion)
{
	if (HasAuthority())
	{
		Super::SetGrenadeExplosionTimer_Implementation(TimeBeforeExplosion);
	}
}

void AArenaTacticalGrenade::Halt()
{
	ProjectileMovementComponent->StopMovementImmediately();
	ProjectileMovementComponent->Deactivate();
	CollisionComponent->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	NotifyActionChanged();
	ForceNetUpdate();
}

EArenaTacticalAction AArenaTacticalGrenade::GetAvailableAction() const
{
	if (!HasAuthority() || IsActorBeingDestroyed() || bGrounded || !Tactical.bSuspend)
	{
		return EArenaTacticalAction::Wait;
	}
	if (bSuspended)
	{
		return CanDetonateRemotely() ? EArenaTacticalAction::Detonate : EArenaTacticalAction::Wait;
	}
	return EArenaTacticalAction::Suspend;
}

void AArenaTacticalGrenade::NotifyActionChanged()
{
	if (UArenaTacticalGrenadeItemInstance* Item = ControlItem.Get())
	{
		Item->UpdateGrenade(this);
	}
}

void AArenaTacticalGrenade::ExecuteAction(EArenaTacticalAction Action)
{
	if (Action != GetAvailableAction())
	{
		return;
	}
	if (Action == EArenaTacticalAction::Detonate)
	{
		Detonate();
		return;
	}
	if (Action != EArenaTacticalAction::Suspend)
	{
		return;
	}

	bSuspended = true;
	Halt();
	if (Tactical.PullRadiusCm > 0.0f)
	{
		GetWorldTimerManager().SetTimer(PullTimer, this, &ThisClass::PullEnemies, FMath::Max(0.01f, PullDelay), false);
	}
}

bool AArenaTacticalGrenade::IsEnemy(const ACharacter* Target) const
{
	const UArenaTeamSubsystem* Teams = GetWorld()->GetSubsystem<UArenaTeamSubsystem>();
	const UAbilitySystemComponent* ASC = GetSourceAbilitySystem();
	const UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Target);
	return IsValid(Target) && Target != GetInstigator() && (!Health || !Health->IsDeadOrDying()) &&
		Teams && ASC && Teams->CompareTeams(ASC->GetOwnerActor(), Target) == EArenaTeamComparison::DifferentTeams;
}

void AArenaTacticalGrenade::PullEnemies()
{
	FHitResult Ground;
	const FVector Start = GetActorLocation();
	if (!HasAuthority() || !bSuspended || !ArenaGroundArea::Trace(GetWorld(), Start, Start - FVector::UpVector * 10000.0f, this, Ground))
	{
		return;
	}
	const float Radius = Tactical.PullRadiusCm;
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		ACharacter* Target = *It;
		if (!IsEnemy(Target))
		{
			continue;
		}
		const FVector Center = Ground.ImpactPoint + FVector::UpVector * Target->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
		const FVector Delta = Center - Target->GetActorLocation();
		FHitResult Hit;
		if (Delta.SizeSquared() <= FMath::Square(Radius) && !ArenaGroundArea::Trace(GetWorld(), Center, Target->GetActorLocation(), this, Hit) &&
			!ArenaGroundArea::Trace(GetWorld(), Start, Target->GetActorLocation(), this, Hit))
		{
			Target->LaunchCharacter(Delta.GetSafeNormal2D() * PullSpeed + FVector::UpVector * 140.0f, true, true);
		}
	}
}

void AArenaTacticalGrenade::OnBounce(const FHitResult& Hit, const FVector& ImpactVelocity)
{
	if (Tactical.bStopOnGround && Hit.ImpactNormal.Z >= 0.7f && !Cast<APawn>(Hit.GetActor()))
	{
		OnStop(Hit);
	}
}

void AArenaTacticalGrenade::OnStop(const FHitResult& Hit)
{
	if (HasAuthority() && !bSuspended && !bGrounded && Hit.ImpactNormal.Z >= 0.7f && !IsActorBeingDestroyed())
	{
		bGrounded = true;
		Halt();
		Arm();
	}
}

bool AArenaTacticalGrenade::IsNearGround() const
{
	FHitResult Hit;
	return ArenaGroundArea::Trace(GetWorld(), GetActorLocation(), GetActorLocation() - FVector::UpVector * 32.0f, this, Hit) &&
		Hit.ImpactNormal.Z >= 0.7f;
}

bool AArenaTacticalGrenade::Kick(const FVector& Velocity)
{
	if (!HasAuthority() || bSuspended || IsActorBeingDestroyed() || (!bGrounded && !IsNearGround()))
	{
		return false;
	}
	// A triggered alarm and the original fuse are independent deadlines and both survive a kick.
	Disarm();
	bGrounded = false;
	ProjectileMovementComponent->SetUpdatedComponent(CollisionComponent);
	ProjectileMovementComponent->Activate(true);
	ProjectileMovementComponent->Velocity = Velocity;
	ProjectileMovementComponent->UpdateComponentVelocity();
	NotifyActionChanged();
	ForceNetUpdate();
	return true;
}

void AArenaTacticalGrenade::Arm()
{
	const float Reach = FMath::Clamp(Tactical.TripwireLengthCm, 0.0f, 3000.0f);
	if (Reach > 0.0f)
	{
		const FVector Origin = GetActorLocation();
		auto EndPoint = [this, Origin](const FVector& End)
		{
			FHitResult Hit;
			return ArenaGroundArea::Trace(GetWorld(), Origin, End, this, Hit) ? Hit.ImpactPoint : End;
		};
		WireStart = EndPoint(Origin - Lateral * Reach);
		WireEnd = EndPoint(Origin + Lateral * Reach);
		if (WireClass && GetWireSpan() > 1.0f)
		{
			Wire = GetWorld()->SpawnActor<AActor>(WireClass, (WireStart + WireEnd) * 0.5f, Lateral.Rotation());
			if (Wire.IsValid())
			{
				// Apply the clipped span after the Blueprint has constructed its root, before the initial network update.
				Wire->SetActorScale3D(FVector(GetWireSpan(), 1.0f, 1.0f));
			}
		}
	}
	if (!bAlarmed && (Reach > 0.0f || Tactical.SensorRadiusCm > 0.0f))
	{
		GetWorldTimerManager().SetTimer(SensorTimer, this, &ThisClass::CheckSensors, 0.03f, true, 0.0f);
	}
}

void AArenaTacticalGrenade::CheckSensors()
{
	if (!bGrounded || bAlarmed)
	{
		return;
	}
	const float Radius = Tactical.SensorRadiusCm;
	const FVector Origin = GetActorLocation();
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		ACharacter* Target = *It;
		if (!IsEnemy(Target))
		{
			continue;
		}

		float BodyRadius = 0.0f;
		float HalfHeight = 0.0f;
		Target->GetCapsuleComponent()->GetScaledCapsuleSize(BodyRadius, HalfHeight);
		const FVector Location = Target->GetActorLocation();
		const FVector Feet = Location - FVector::UpVector * HalfHeight;
		const bool bNear = FVector::DistSquared(Feet, Origin) <= FMath::Square(Radius);
		const bool bCrossed = GetWireSpan() > 1.0f && FMath::Abs(Location.Z - Origin.Z) <= HalfHeight &&
			FVector::DistSquared2D(Location, FMath::ClosestPointOnSegment(Location, WireStart, WireEnd)) <= FMath::Square(BodyRadius);
		FHitResult Block;
		if ((bNear || bCrossed) && !ArenaGroundArea::Trace(GetWorld(), Origin, Location, this, Block))
		{
			AlertLocation = Location;
			bAlarmed = true;
			GetWorldTimerManager().ClearTimer(SensorTimer);
			if (AlarmClass)
			{
				Alarm = GetWorld()->SpawnActor<AActor>(AlarmClass, Origin, FRotator::ZeroRotator);
			}
			GetWorldTimerManager().SetTimer(AlarmTimer, this, &ThisClass::Detonate, FMath::Max(0.01f, AlarmDelay), false);
			break;
		}
	}
}

void AArenaTacticalGrenade::Disarm()
{
	GetWorldTimerManager().ClearTimer(SensorTimer);
	if (Wire.IsValid())
	{
		Wire->Destroy();
	}
	WireStart = FVector::ZeroVector;
	WireEnd = FVector::ZeroVector;
}

void AArenaTacticalGrenade::PostDetonation_Implementation()
{
	Super::PostDetonation_Implementation();
	if (!HasAuthority())
	{
		return;
	}
	if (Tactical.GroundArea)
	{
		SpawnArea();
	}
	if (Tactical.Submunition && Tactical.Submunition != GetGrenadeDefinitionData())
	{
		Split();
	}
}

void AArenaTacticalGrenade::SpawnArea() const
{
	const bool bStrip = bGrounded && GetWireSpan() > 1.0f;
	const FVector Origin = bStrip ? (WireStart + WireEnd) * 0.5f : GetActorLocation();
	const FTransform Placement(Lateral.Rotation(), Origin);
	AArenaGroundAreaEffect* Field = GetWorld()->SpawnActorDeferred<AArenaGroundAreaEffect>(
		AArenaGroundAreaEffect::StaticClass(), Placement, GetOwner(), GetInstigator(), ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Field)
	{
		FArenaGroundAreaSettings Settings = Tactical.GroundArea->Settings;
		Settings.bFallToGround = Settings.bFallToGround && !bGrounded;
		if (bStrip)
		{
			Settings.StripHalfWidth = FireStripHalfWidth;
			Settings.Radius = GetWireSpan() * 0.5f;
		}
		Field->SetSource(GetInstigator(), GetSourceAbilitySystem());
		Field->SetSourceGrenadeDefinition(GetSourceGrenadeDefinition());
		Field->Initialize(Settings);
		Field->FinishSpawning(Placement);
	}
}

void AArenaTacticalGrenade::Split() const
{
	const int32 Count = FMath::Clamp(Tactical.SubmunitionCount, 0, 16);
	const bool bOnFloor = bGrounded || IsNearGround();
	const bool bTargeted = bAlarmed && Tactical.bStopOnGround;
	const float Aim = (AlertLocation - GetActorLocation()).Rotation().Yaw;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		const float Yaw = bTargeted ? Aim + (Index - (Count - 1) * 0.5f) * 25.0f : 360.0f * Index / Count;
		const FRotator Rotation(bOnFloor ? 28.0f : -45.0f, Yaw, 0.0f);
		const FVector Start = GetActorLocation() + Rotation.Vector() * 12.0f;
		if (AArenaGrenadeBase* Spawned = UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(
			this, FTransform(Rotation, Start), Tactical.Submunition, GetOwner(), GetInstigator()))
		{
			Spawned->SetSourceAbilitySystem(GetSourceAbilitySystem());
			Spawned->SetSourceGrenadeDefinition(GetSourceGrenadeDefinition());
		}
	}
}

void AArenaTacticalGrenade::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UArenaTacticalGrenadeItemInstance* Item = ControlItem.Get())
	{
		Item->ReleaseGrenade(this);
	}
	ControlItem.Reset();
	Disarm();
	GetWorldTimerManager().ClearTimer(PullTimer);
	GetWorldTimerManager().ClearTimer(AlarmTimer);
	if (Alarm.IsValid())
	{
		Alarm->Destroy();
	}
	Super::EndPlay(EndPlayReason);
}
