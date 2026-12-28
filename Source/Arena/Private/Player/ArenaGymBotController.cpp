// Copyright Ludens Studio. All Rights Reserved.

#include "Player/ArenaGymBotController.h"

#include "Actor/ArenaGymPatrolPoint.h"
#include "ArenaLogChannels.h"
#include "Character/ArenaCharacter.h"
#include "Character/ArenaHealthComponent.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Messages/ArenaEliminationMessage.h"
#include "Player/ArenaPlayerState.h"
#include "Teams/ArenaTeamSubsystem.h"
#include "TimerManager.h"

AArenaGymBotController::AArenaGymBotController()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = false;
	bReplicates = false;
}

FGenericTeamId AArenaGymBotController::GetGenericTeamId() const
{
	return IntegerToGenericTeamId(1);
}

void AArenaGymBotController::StartPatrol(AArenaGymPatrolPoint* Point, TSubclassOf<AArenaCharacter> CharacterClass)
{
	if (!HasAuthority() || !IsValid(Point) || !CharacterClass || Route.IsValid())
	{
		return;
	}

	if (!PlayerState)
	{
		InitPlayerState();
	}
	AArenaPlayerState* State = GetPlayerState<AArenaPlayerState>();
	if (!State)
	{
		UE_LOG(LogArena, Error, TEXT("Failed to create training player state for %s"), *GetNameSafe(Point));
		Destroy();
		return;
	}

	State->SetIsABot(true);
	State->SetGenericTeamId(GetGenericTeamId());
	State->SetPlayerName(Point->Callsign);
	TargetClass = CharacterClass;
	Route = Point;
	EliminationListener.Unregister();
	EliminationListener = UGameplayMessageSubsystem::Get(this).RegisterListener(
		TAG_Arena_Elimination_Settled, this, &ThisClass::HandleTargetDeath);
	SpawnTarget();
}

void AArenaGymBotController::SpawnTarget()
{
	const AArenaGymPatrolPoint* Point = Route.Get();
	if (!Point || bStopping || GetPawn() || !PlayerState)
	{
		return;
	}

	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding;
	Params.Owner = this;
	AArenaCharacter* Target = GetWorld()->SpawnActor<AArenaCharacter>(TargetClass, Point->GetActorLocation(),
		Point->GetActorRotation(), Params);
	if (!Target)
	{
		// A player may be occupying the spawn. Retry without overlapping their capsule.
		GetWorldTimerManager().SetTimer(RespawnTimer, this, &ThisClass::SpawnTarget, 0.5f);
		return;
	}

	ResetIgnoreMoveInput();
	ChangeState(NAME_Playing);
	Possess(Target);
	Target->GetCharacterMovement()->MaxWalkSpeed = FMath::Max(0.0f, Point->PatrolSpeed);
	bMovingToEnd = true;
	SetActorTickEnabled(Point->PatrolSpeed > 0.0f && Point->EndOffset.Size2D() > 100.0f);
}

void AArenaGymBotController::HandleTargetDeath(FGameplayTag Channel, const FArenaEliminationMessage& Message)
{
	if (!HasAuthority() || Message.VictimState != GetPlayerState<AArenaPlayerState>() || !Message.Killer)
	{
		return;
	}

	// The gym has no deathmatch scoring component. Count only eliminations in this lane.
	if (UArenaTeamSubsystem* Teams = GetWorld()->GetSubsystem<UArenaTeamSubsystem>())
	{
		Teams->AddTeamTagStack(Message.Killer->GetTeamId(), FGameplayTag::RequestGameplayTag(TEXT("Score.Elimination")), 1);
	}
}

void AArenaGymBotController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);

	AArenaCharacter* Target = GetPawn<AArenaCharacter>();
	const AArenaGymPatrolPoint* Point = Route.Get();
	const UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Target);
	if (!Target || !Point || !Health || Health->IsDeadOrDying())
	{
		return;
	}

	const FVector Start = Point->GetActorLocation();
	const FVector End = Point->GetActorTransform().TransformPosition(Point->EndOffset);
	FVector ToGoal = (bMovingToEnd ? End : Start) - Target->GetActorLocation();
	if (ToGoal.SizeSquared2D() < FMath::Square(45.0f))
	{
		bMovingToEnd = !bMovingToEnd;
		ToGoal = (bMovingToEnd ? End : Start) - Target->GetActorLocation();
	}

	const FVector Direction = ToGoal.GetSafeNormal2D();
	SetControlRotation(Direction.Rotation());
	Target->AddMovementInput(Direction);
}

void AArenaGymBotController::OnUnPossess()
{
	SetActorTickEnabled(false);
	Super::OnUnPossess();
	if (!bStopping && Route.IsValid() && !GetWorld()->bIsTearingDown)
	{
		GetWorldTimerManager().SetTimer(RespawnTimer, this, &ThisClass::SpawnTarget, FMath::Max(0.25f, Route->RespawnDelay));
	}
}

void AArenaGymBotController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bStopping = true;
	EliminationListener.Unregister();
	GetWorldTimerManager().ClearTimer(RespawnTimer);
	Super::EndPlay(EndPlayReason);
}
