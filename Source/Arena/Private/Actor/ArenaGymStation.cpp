// Copyright Ludens Studio. All Rights Reserved.

#include "Actor/ArenaGymStation.h"

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "Actor/ArenaGroundAreaDefinition.h"
#include "Actor/ArenaGroundAreaEffect.h"
#include "ArenaLogChannels.h"
#include "Character/ArenaCharacter.h"
#include "Character/ArenaHealthComponent.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/TargetPoint.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameMode/ArenaCombatGymMode.h"
#include "GameState/ArenaGameState.h"
#include "GameplayEffect.h"
#include "Player/ArenaProgressionComponent.h"
#include "TimerManager.h"

AArenaGymStation::AArenaGymStation()
{
	bReplicates = true;
	bAlwaysRelevant = true;

	Trigger = CreateDefaultSubobject<UBoxComponent>(TEXT("Trigger"));
	SetRootComponent(Trigger);
	Trigger->InitBoxExtent(TriggerExtent);
	Trigger->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Trigger->SetCollisionResponseToAllChannels(ECR_Ignore);
	Trigger->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	Trigger->SetCanEverAffectNavigation(false);
	// Object queries for the incendiary surface must not treat the invisible volume as a floor.
	Trigger->ComponentTags.Add(TEXT("GroundArea.TraceIgnore"));

	PickupMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PickupMesh"));
	PickupMesh->SetupAttachment(Trigger);
	PickupMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	PickupMesh->SetGenerateOverlapEvents(false);
	PickupMesh->SetCanEverAffectNavigation(false);
}

void AArenaGymStation::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	Trigger->SetBoxExtent(TriggerExtent);
	Trigger->SetCollisionEnabled(Kind == EArenaGymStationKind::Fire ? ECollisionEnabled::NoCollision : ECollisionEnabled::QueryOnly);
}

void AArenaGymStation::BeginPlay()
{
	Super::BeginPlay();

	if (!HasAuthority() || !GetWorld()->GetAuthGameMode<AArenaCombatGymMode>())
	{
		return;
	}
	if (Kind == EArenaGymStationKind::Fire)
	{
		CreateFire();
		return;
	}
	Trigger->OnComponentBeginOverlap.AddDynamic(this, &ThisClass::HandleEnter);
	if (Kind == EArenaGymStationKind::Reset)
	{
		Trigger->OnComponentEndOverlap.AddDynamic(this, &ThisClass::HandleExit);
	}
}

void AArenaGymStation::CreateFire()
{
	AArenaGameState* Game = GetWorld()->GetGameState<AArenaGameState>();
	if (!FireDefinition || !Game || !Game->GetArenaAbilitySystemComponent())
	{
		UE_LOG(LogArena, Error, TEXT("Missing ground area or environmental ability system for %s"), *GetName());
		return;
	}

	const FTransform Transform(GetActorRotation(), GetActorLocation());
	AArenaGroundAreaEffect* Area = GetWorld()->SpawnActorDeferred<AArenaGroundAreaEffect>(
		AArenaGroundAreaEffect::StaticClass(), Transform, this, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
	if (Area)
	{
		// No player instigator. The gym owns a permanent copy of the same fire settings used in combat.
		FArenaGroundAreaSettings Settings = FireDefinition->Settings;
		Settings.Lifetime = TNumericLimits<float>::Max();
		Area->SetSource(nullptr, Game->GetArenaAbilitySystemComponent());
		Area->Initialize(Settings);
		Area->FinishSpawning(Transform);
		Field = Area;
	}
}

void AArenaGymStation::HandleEnter(UPrimitiveComponent* Overlapped, AActor* Other, UPrimitiveComponent* OtherComponent,
	int32 BodyIndex, bool bFromSweep, const FHitResult& Sweep)
{
	AArenaCharacter* Player = Cast<AArenaCharacter>(Other);
	if (!Player || OtherComponent != Player->GetCapsuleComponent() || !Player->IsPlayerControlled() || IsHidden())
	{
		return;
	}

	UArenaAbilitySystemComponent* ASC = Player->GetArenaAbilitySystemComponent();
	const UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Player);
	const auto* Phases = GetWorld()->GetSubsystem<UArenaGamePhaseSubsystem>();
	if (!ASC || ASC->GetAvatarActor() != Player || !Health || Health->IsDeadOrDying() || Health->GetHealth() <= 0.0f ||
		!Phases || !Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing"))))
	{
		return;
	}

	switch (Kind)
	{
	case EArenaGymStationKind::Charge:
		if (UArenaProgressionComponent* Progression = UArenaProgressionComponent::Find(Player))
		{
			if (Progression->GetSnapshot().Avatar == Player && Progression->AddTrainingCharge(Charge))
			{
				ConsumePickup();
			}
		}
		break;
	case EArenaGymStationKind::Heal:
		if (HealEffect && Health->GetHealth() < Health->GetMaxHealth())
		{
			const float Before = Health->GetHealth();
			ASC->ApplyGameplayEffectToSelf(HealEffect.GetDefaultObject(), 1.0f, ASC->MakeEffectContext());
			if (Health->GetHealth() > Before)
			{
				ConsumePickup();
			}
		}
		break;
	case EArenaGymStationKind::Reset:
		GetWorldTimerManager().SetTimer(PendingResets.FindOrAdd(Player),
			FTimerDelegate::CreateUObject(this, &ThisClass::FinishReset, TWeakObjectPtr<AArenaCharacter>(Player)), 1.0f, false);
		break;
	case EArenaGymStationKind::Portal:
		if (IsValid(Destination) && Player->TeleportTo(Destination->GetActorLocation(), Destination->GetActorRotation()))
		{
			Player->GetCharacterMovement()->StopMovementImmediately();
			if (AController* Controller = Player->GetController())
			{
				Controller->SetControlRotation(Destination->GetActorRotation());
				Controller->ClientSetRotation(Destination->GetActorRotation());
			}
		}
		break;
	case EArenaGymStationKind::Launch:
		Player->LaunchCharacter(GetActorRotation().RotateVector(LaunchVelocity), true, true);
		break;
	case EArenaGymStationKind::Fire:
		break;
	}
}

void AArenaGymStation::HandleExit(UPrimitiveComponent* Overlapped, AActor* Other, UPrimitiveComponent* OtherComponent, int32 BodyIndex)
{
	AArenaCharacter* Player = Cast<AArenaCharacter>(Other);
	if (Player && OtherComponent == Player->GetCapsuleComponent())
	{
		FTimerHandle Timer;
		if (PendingResets.RemoveAndCopyValue(Player, Timer))
		{
			GetWorldTimerManager().ClearTimer(Timer);
		}
	}
}

void AArenaGymStation::FinishReset(TWeakObjectPtr<AArenaCharacter> Player)
{
	PendingResets.Remove(Player);
	if (Player.IsValid() && Trigger->IsOverlappingComponent(Player->GetCapsuleComponent()))
	{
		if (UArenaProgressionComponent* Progression = UArenaProgressionComponent::Find(Player.Get()))
		{
			if (Progression->GetSnapshot().Avatar == Player.Get())
			{
				Progression->RefundTrainingBuild();
			}
		}
	}
}

void AArenaGymStation::ConsumePickup()
{
	SetActorHiddenInGame(true);
	ForceNetUpdate();
	GetWorldTimerManager().SetTimer(PickupTimer, this, &ThisClass::RestorePickup, FMath::Max(0.1f, PickupRespawnTime));
}

void AArenaGymStation::RestorePickup()
{
	// Only a new entry consumes the respawned pickup. Standing still cannot farm charge.
	SetActorHiddenInGame(false);
	ForceNetUpdate();
}

void AArenaGymStation::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	GetWorldTimerManager().ClearTimer(PickupTimer);
	for (auto& Entry : PendingResets)
	{
		GetWorldTimerManager().ClearTimer(Entry.Value);
	}
	PendingResets.Reset();
	if (Field.IsValid() && !GetWorld()->bIsTearingDown)
	{
		Field->Destroy();
	}
	Super::EndPlay(EndPlayReason);
}
