// Copyright Ludens Studio. All Rights Reserved.

#include "Weapon/ArenaDeploymentBehaviorComponent.h"

#include "AIController.h"
#include "AbilitySystemComponent.h"
#include "Actor/ArenaGroundAreaEffect.h"
#include "Actor/ArenaGroundAreaTrace.h"
#include "Character/ArenaCharacter.h"
#include "Character/ArenaHealthComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerState.h"
#include "Inventory/ArenaSkillSettings.h"
#include "Navigation/PathFollowingComponent.h"
#include "System/ArenaSystemStatics.h"
#include "Teams/ArenaTeamSubsystem.h"
#include "TimerManager.h"
#include "Weapon/ArenaDeploymentDefinitionData.h"
#include "Weapon/ArenaGrenadeBase.h"
#include "Weapon/ArenaGrenadeDefinitionData.h"

namespace
{
	FVector ClipTravel(UWorld* World, const AActor* Ignore, const FVector& From, const FVector& To)
	{
		FHitResult Hit;
		if (ArenaGroundArea::Trace(World, From, To, Ignore, Hit))
		{
			return From + (To - From).GetSafeNormal() * FMath::Max(Hit.Distance - 35.0f, 0.0f);
		}
		return To;
	}
}

UArenaDeploymentBehaviorComponent::UArenaDeploymentBehaviorComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

AActor* UArenaDeploymentBehaviorComponent::Deploy(AArenaCharacter* Caster, const UArenaDeploymentDefinitionData* Data,
	const FArenaDeploymentSettings& Settings)
{
	if (!IsValid(Caster) || !Caster->HasAuthority() || !IsValid(Data) || !Data->SupportsDeploymentAbility())
	{
		return nullptr;
	}

	UWorld* World = Caster->GetWorld();
	const FRotator Facing(0.0f, Caster->GetControlRotation().Yaw, 0.0f);
	const FVector Location = Caster->GetActorLocation();
	const FVector Spawn = ClipTravel(World, Caster, Location, Location + Facing.RotateVector(Data->DeployLocationOffset));
	const FTransform Transform(Facing + Data->DeployRotationOffset, Spawn, Data->DeployScaleOffset);
	FActorSpawnParameters Params;
	Params.Instigator = Caster;
	Params.Owner = Caster->GetPlayerState();
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;
	AActor* Actor = World->SpawnActor<AActor>(Data->DeployActor, Transform, Params);
	if (!IsValid(Actor))
	{
		return nullptr;
	}

	Actor->SetReplicates(true);
	Actor->SetReplicateMovement(true);
	UArenaDeploymentBehaviorComponent* Behavior = NewObject<UArenaDeploymentBehaviorComponent>(Actor);
	Behavior->Definition = Data;
	Behavior->RegisterComponent();
	Behavior->Initialize(Caster, Settings);
	return Actor;
}

void UArenaDeploymentBehaviorComponent::Initialize(AArenaCharacter* Caster, const FArenaDeploymentSettings& Settings)
{
	Summoner = Caster;
	Source = Caster->GetAbilitySystemComponent();
	Fire = Settings.GroundArea;
	Start = GetOwner()->GetActorLocation();
	StartTime = GetWorld()->GetTimeSeconds();
	GetOwner()->SetLifeSpan(Definition->LifetimeSeconds);
	switch (Definition->Behavior)
	{
	case EArenaDeploymentBehavior::Pursuit:
		{
			ACharacter* Bot = CastChecked<ACharacter>(GetOwner());
			AAIController* AI = GetWorld()->SpawnActor<AAIController>(Definition->DeployActorController, Start, Bot->GetActorRotation());
			if (!AI)
			{
				Bot->Destroy();
				return;
			}
			SpawnedController = AI;
			AI->Possess(Bot);
			if (const UArenaTeamSubsystem* Teams = GetWorld()->GetSubsystem<UArenaTeamSubsystem>())
			{
				AI->SetGenericTeamId(IntegerToGenericTeamId(Teams->FindTeamFromObject(Caster)));
			}
			Bot->GetCharacterMovement()->MaxWalkSpeed = Definition->TravelSpeed;
			AmbushRadius = Settings.AmbushRadiusCm;
			GetWorld()->GetTimerManager().SetTimer(PursuitTimer, this, &ThisClass::Pursue, 0.1f, true, 0.0f);
			break;
		}
	case EArenaDeploymentBehavior::Bombardment:
		{
			bTargeted = Settings.bAimAtTarget;
			TurnAfter = FMath::Clamp(Settings.ReturnAfterDrops, 0, Definition->DropCount);
			const float TravelSeconds = Definition->DropInterval * (TurnAfter > 0 ? TurnAfter : Definition->DropCount);
			FVector Target = Start + GetOwner()->GetActorForwardVector() * TravelSeconds * Definition->TravelSpeed;
			if (bTargeted)
			{
				FVector Eye;
				FRotator Aim;
				Caster->GetActorEyesViewPoint(Eye, Aim);
				if (AController* Controller = Caster->GetController())
				{
					Controller->GetPlayerViewPoint(Eye, Aim);
				}
				const FVector AimEnd = Eye + Aim.Vector() * Definition->TargetRange;
				FCollisionQueryParams Query(SCENE_QUERY_STAT(ArenaDroneAim), false, Caster);
				Query.AddIgnoredActor(GetOwner());
				FHitResult Hit;
				Target = GetWorld()->LineTraceSingleByChannel(Hit, Eye, AimEnd, ECC_Visibility, Query) ? Hit.ImpactPoint : AimEnd;
				Target.Z = Start.Z;
			}
			End = ClipTravel(GetWorld(), GetOwner(), Start, Target);
			// Keep the actor alive until the final scheduled payload, including on a long server frame.
			GetOwner()->SetLifeSpan(Definition->LifetimeSeconds + 1.0f);
			SetComponentTickEnabled(true);
			break;
		}
	case EArenaDeploymentBehavior::Barrier:
		{
			bFollow = Settings.bFollowCaster;
			SetComponentTickEnabled(bFollow);
			if (Settings.RepelSpeedCmPerSec > 0.0f)
			{
				Repel(Settings.RepelSpeedCmPerSec);
			}
			break;
		}
	default:
		break;
	}
}

bool UArenaDeploymentBehaviorComponent::IsEnemy(const ACharacter* Target) const
{
	const UArenaTeamSubsystem* Teams = GetWorld()->GetSubsystem<UArenaTeamSubsystem>();
	const UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Target);
	return IsValid(Target) && Target != GetOwner() && Target != Summoner.Get() && (!Health || !Health->IsDeadOrDying()) &&
		Source.IsValid() && Teams && Teams->CompareTeams(Source->GetOwnerActor(), Target) == EArenaTeamComparison::DifferentTeams;
}

void UArenaDeploymentBehaviorComponent::Pursue()
{
	ACharacter* Bot = CastChecked<ACharacter>(GetOwner());
	AAIController* AI = Cast<AAIController>(Bot->GetController());
	if (!AI || bPouncing)
	{
		return;
	}

	const FVector Here = Bot->GetActorLocation();
	double Best = AmbushRadius > 0.0f ? FMath::Square(AmbushRadius) : TNumericLimits<double>::Max();
	ACharacter* Target = nullptr;
	for (TActorIterator<AArenaCharacter> It(GetWorld()); It; ++It)
	{
		const double DistanceSq = FVector::DistSquared(Here, It->GetActorLocation());
		if (DistanceSq <= Best && IsEnemy(*It))
		{
			// A closer enemy behind cover must not hide a valid ambush target.
			FHitResult Obstruction;
			if (AmbushRadius > 0.0f && ArenaGroundArea::Trace(GetWorld(), Here, It->GetActorLocation(), Bot, Obstruction))
			{
				continue;
			}
			Target = *It;
			Best = DistanceSq;
		}
	}

	SetComponentTickEnabled(false);
	if (Target)
	{
		FHitResult Hit;
		const FVector Delta = Target->GetActorLocation() - Here;
		const float Range = AmbushRadius > 0.0f ? AmbushRadius : Definition->PounceDistance;
		const bool bVisible = AmbushRadius > 0.0f || !ArenaGroundArea::Trace(GetWorld(), Here, Target->GetActorLocation(), Bot, Hit);
		if (Best <= FMath::Square(Range) && bVisible)
		{
			bPouncing = true;
			GetWorld()->GetTimerManager().ClearTimer(PursuitTimer);
			AI->StopMovement();
			const float Flight = Definition->PounceSeconds;
			const float Lift = -0.5f * GetWorld()->GetGravityZ() * Flight;
			Bot->LaunchCharacter(Delta / Flight + FVector::UpVector * Lift, true, true);
			GetWorld()->GetTimerManager().SetTimer(DetonationTimer, this, &ThisClass::Explode, Flight, false);
		}
		else if (AmbushRadius <= 0.0f)
		{
			// Path following needs navigation data even for a direct move request on some maps.
			// Drive an unobstructed chase with character movement and use the navmesh around cover.
			if (bVisible)
			{
				if (AI->GetMoveStatus() != EPathFollowingStatus::Idle)
				{
					AI->StopMovement();
				}
				SetComponentTickEnabled(true);
			}
			else if (Chasing.Get() != Target || AI->GetMoveStatus() == EPathFollowingStatus::Idle)
			{
				AI->MoveToActor(Target, 60.0f);
			}
		}
	}
	else if (Chasing.IsValid())
	{
		AI->StopMovement();
	}
	Chasing = Target;
}

void UArenaDeploymentBehaviorComponent::Explode()
{
	const FTransform Transform(GetOwner()->GetActorRotation(), GetOwner()->GetActorLocation());
	SpawnPayload(true);
	if (Fire)
	{
		AArenaGroundAreaEffect* Area = GetWorld()->SpawnActorDeferred<AArenaGroundAreaEffect>(
			AArenaGroundAreaEffect::StaticClass(), Transform, GetOwner()->GetOwner(), Summoner.Get(), ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		if (Area)
		{
			Area->SetSource(Summoner.Get(), Source.Get());
			Area->SetSourceGrenadeDefinition(Definition->Payload);
			Area->Initialize(Fire->Settings);
			Area->FinishSpawning(Transform);
		}
	}
	GetOwner()->Destroy();
}

void UArenaDeploymentBehaviorComponent::Fly()
{
	const double Elapsed = GetWorld()->GetTimeSeconds() - StartTime;
	const double Interval = Definition->DropInterval;
	const double TurnTime = TurnAfter * Interval;
	const double TimeOnPath = TurnAfter > 0 && Elapsed > TurnTime ? FMath::Max(0.0, 2.0 * TurnTime - Elapsed) : Elapsed;
	const double Distance = FVector::Distance(End, Start);
	const double Flight = bTargeted ? FMath::Min(Interval, Distance / Definition->TravelSpeed) :
		(TurnAfter > 0 ? TurnTime : Definition->DropCount * Interval);
	const double Alpha = Flight > 0.0 ? FMath::Clamp(TimeOnPath / Flight, 0.0, 1.0) : 1.0;
	GetOwner()->SetActorLocation(FMath::Lerp(Start, End, Alpha));

	while (Drops < Definition->DropCount && Elapsed >= Interval * (Drops + 1))
	{
		SpawnPayload(false);
		++Drops;
	}
	if (Drops == Definition->DropCount)
	{
		GetOwner()->Destroy();
	}
}

void UArenaDeploymentBehaviorComponent::SpawnPayload(bool bDetonate)
{
	const FTransform Transform(FRotator(-90.0f, 0.0f, 0.0f), GetOwner()->GetActorLocation());
	if (AArenaGrenadeBase* Grenade = UArenaSystemStatics::SpawnGrenadeByGrenadeDefinition(
		this, Transform, Definition->Payload, GetOwner()->GetOwner(), Summoner.Get()))
	{
		Grenade->SetSourceAbilitySystem(Source.Get());
		if (bDetonate)
		{
			Grenade->SetGrenadeExplosionTimer(0.0f);
		}
	}
}

void UArenaDeploymentBehaviorComponent::Repel(float Speed)
{
	for (TActorIterator<ACharacter> It(GetWorld()); It; ++It)
	{
		ACharacter* Target = *It;
		const FVector Delta = Target->GetActorLocation() - Start;
		if (IsEnemy(Target) && Delta.SizeSquared() <= FMath::Square(Definition->BarrierRadius))
		{
			const FVector Out = Delta.GetSafeNormal2D(UE_SMALL_NUMBER, GetOwner()->GetActorForwardVector());
			Target->LaunchCharacter(Out * Speed + FVector::UpVector * 280.0f, true, true);
		}
	}
}

void UArenaDeploymentBehaviorComponent::TickComponent(float DeltaSeconds, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaSeconds, TickType, ThisTickFunction);
	if (bFollow)
	{
		if (Summoner.IsValid())
		{
			GetOwner()->SetActorLocation(Summoner->GetActorLocation());
		}
		else
		{
			SetComponentTickEnabled(false);
		}
	}
	else if (Definition->Behavior == EArenaDeploymentBehavior::Bombardment)
	{
		Fly();
	}
	else if (Definition->Behavior == EArenaDeploymentBehavior::Pursuit && Chasing.IsValid() && !bPouncing)
	{
		ACharacter* Bot = CastChecked<ACharacter>(GetOwner());
		const FVector Heading = (Chasing->GetActorLocation() - Bot->GetActorLocation()).GetSafeNormal2D();
		Bot->AddMovementInput(Heading);
		if (AController* Controller = Bot->GetController())
		{
			Controller->SetControlRotation(Heading.Rotation());
		}
	}
}

void UArenaDeploymentBehaviorComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorld()->GetTimerManager().ClearTimer(PursuitTimer);
	GetWorld()->GetTimerManager().ClearTimer(DetonationTimer);
	// Pawn destruction normally releases the AI. An earlier unpossess bypasses that path.
	AAIController* AI = SpawnedController.Get();
	if (AI && !GetWorld()->bIsTearingDown && (!AI->GetPawn() || AI->GetPawn() == GetOwner()))
	{
		if (AI->GetPawn())
		{
			AI->UnPossess();
		}
		AI->Destroy();
	}
	Super::EndPlay(EndPlayReason);
}
