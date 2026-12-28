// Copyright Ludens Studio. All Rights Reserved.

#include "GameMode/ArenaCombatGymMode.h"

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/Phases/ArenaGamePhaseAbility.h"
#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "Actor/ArenaGymPatrolPoint.h"
#include "ArenaLogChannels.h"
#include "Character/ArenaCharacter.h"
#include "Character/ArenaHealthComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "Player/ArenaGymBotController.h"
#include "Player/ArenaPlayerState.h"
#include "TimerManager.h"

AArenaCombatGymMode::AArenaCombatGymMode()
{
	bDelayedStart = true;
}

void AArenaCombatGymMode::BeginPlay()
{
	Super::BeginPlay();

	// Team creation and player start registration finish during world BeginPlay.
	GetWorldTimerManager().SetTimerForNextTick(this, &ThisClass::StartMatch);
}

AActor* AArenaCombatGymMode::ChoosePlayerStart_Implementation(AController* Player)
{
	if (Player && Player->IsPlayerController())
	{
		if (AArenaPlayerState* State = Player->GetPlayerState<AArenaPlayerState>())
		{
			State->SetGenericTeamId(IntegerToGenericTeamId(2));
		}
	}
	return Super::ChoosePlayerStart_Implementation(Player);
}

void AArenaCombatGymMode::HandleMatchHasStarted()
{
	Super::HandleMatchHasStarted();

	// Do not start the deathmatch scoring component's warmup, victory goal or countdown.
	UArenaGamePhaseSubsystem* Phases = GetWorld()->GetSubsystem<UArenaGamePhaseSubsystem>();
	if (!Phases || !PlayingPhase || !TargetClass || !TrainingShopEffect)
	{
		UE_LOG(LogArena, Error, TEXT("Combat gym requires a playing phase, target character and training shop effect."));
		return;
	}

	Phases->StartPhase(PlayingPhase);
	// Super may already have spawned the initial players, before the playing phase started.
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		if (APlayerController* Player = It->Get())
		{
			HandlePawnChanged(nullptr, Player->GetPawn());
		}
	}

	for (AArenaGymPatrolPoint* Route : TActorRange<AArenaGymPatrolPoint>(GetWorld()))
	{
		if (AArenaGymBotController* Bot = GetWorld()->SpawnActor<AArenaGymBotController>())
		{
			Bot->StartPatrol(Route, TargetClass);
		}
	}
}

void AArenaCombatGymMode::GenericPlayerInitialization(AController* NewPlayer)
{
	Super::GenericPlayerInitialization(NewPlayer);
	if (NewPlayer && NewPlayer->IsPlayerController())
	{
		NewPlayer->OnPossessedPawnChanged.AddUniqueDynamic(this, &ThisClass::HandlePawnChanged);
		HandlePawnChanged(nullptr, NewPlayer->GetPawn());
	}
}

void AArenaCombatGymMode::HandlePawnChanged(APawn* OldPawn, APawn* NewPawn)
{
	RemoveTrainingShopEffect(OldPawn);
	AArenaCharacter* Avatar = Cast<AArenaCharacter>(NewPawn);
	const AArenaPlayerState* State = Avatar ? Avatar->GetPlayerState<AArenaPlayerState>() : nullptr;
	const UArenaGamePhaseSubsystem* Phases = GetWorld()->GetSubsystem<UArenaGamePhaseSubsystem>();
	if (!State || State->IsABot() || !Avatar->IsPlayerControlled() || !TrainingShopEffect || TrainingEffects.Contains(Avatar) ||
		!Phases || !Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing"))))
	{
		return;
	}

	UArenaAbilitySystemComponent* ASC = State->GetArenaAbilitySystemComponent();
	UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Avatar);
	if (ASC && ASC->GetAvatarActor() == Avatar && Health && !Health->IsDeadOrDying() && Health->GetHealth() > 0.0f)
	{
		const FActiveGameplayEffectHandle Handle = ASC->ApplyGameplayEffectToSelf(
			TrainingShopEffect.GetDefaultObject(), 1.0f, ASC->MakeEffectContext());
		if (Handle.IsValid())
		{
			TrainingEffects.Add(Avatar, Handle);
			Health->OnDeathStarted.AddUniqueDynamic(this, &ThisClass::RemoveTrainingShopEffect);
		}
	}
}

void AArenaCombatGymMode::RemoveTrainingShopEffect(AActor* Avatar)
{
	FActiveGameplayEffectHandle Handle;
	if (Avatar && TrainingEffects.RemoveAndCopyValue(Avatar, Handle))
	{
		if (UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Avatar))
		{
			Health->OnDeathStarted.RemoveDynamic(this, &ThisClass::RemoveTrainingShopEffect);
		}
		if (UAbilitySystemComponent* ASC = Handle.GetOwningAbilitySystemComponent())
		{
			ASC->RemoveActiveGameplayEffect(Handle);
		}
	}
}

void AArenaCombatGymMode::Logout(AController* Exiting)
{
	if (Exiting)
	{
		Exiting->OnPossessedPawnChanged.RemoveDynamic(this, &ThisClass::HandlePawnChanged);
		RemoveTrainingShopEffect(Exiting->GetPawn());
	}
	Super::Logout(Exiting);
}

void AArenaCombatGymMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	for (const auto& Entry : TrainingEffects)
	{
		if (UAbilitySystemComponent* ASC = Entry.Value.GetOwningAbilitySystemComponent())
		{
			ASC->RemoveActiveGameplayEffect(Entry.Value);
		}
	}
	TrainingEffects.Reset();
	Super::EndPlay(EndPlayReason);
}
