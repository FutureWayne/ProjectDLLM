// Copyright Ludens Studio. All Rights Reserved.

#include "AbilitySystem/Phases/ArenaGamePhaseAbility_Preparation.h"

#include "AbilitySystem/ArenaGlobalAbilitySystem.h"
#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "ArenaLogChannels.h"
#include "Engine/World.h"
#include "GameState/ArenaGameState.h"
#include "GameplayEffect.h"
#include "System/ArenaDevelopmentStatics.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaGamePhaseAbility_Preparation)

void UArenaGamePhaseAbility_Preparation::ActivateAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	const FGameplayEventData* TriggerEventData)
{
	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (!ActorInfo->IsNetAuthority())
	{
		return;
	}

	UWorld* World = GetWorld();
	AArenaGameState* Game = Cast<AArenaGameState>(ActorInfo->OwnerActor.Get());
	if (!Game || !PlayingPhase || !PreparationEffect)
	{
		UE_LOG(LogArena, Error, TEXT("Missing match preparation configuration on %s"), *GetNameSafe(this));
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	if (UArenaDevelopmentStatics::ShouldSkipDirectlyToGameplay() && !World->URL.HasOption(TEXT("FromLobby")))
	{
		StartCombat();
		return;
	}

	const float Duration = FMath::Max(1.0f, PreparationSeconds);
	Game->SetPreparationEndServerTime(Game->GetServerWorldTimeSeconds() + Duration);
	World->GetSubsystem<UArenaGlobalAbilitySystem>()->ApplyEffectToAll(PreparationEffect);
	World->GetTimerManager().SetTimer(PreparationTimer, this, &ThisClass::StartCombat, Duration);
}

void UArenaGamePhaseAbility_Preparation::StartCombat()
{
	UWorld* World = GetWorld();
	if (World && !World->bIsTearingDown && !World->IsInSeamlessTravel() && IsActive())
	{
		World->GetSubsystem<UArenaGamePhaseSubsystem>()->StartPhase(PlayingPhase);
	}
}

void UArenaGamePhaseAbility_Preparation::EndAbility(const FGameplayAbilitySpecHandle Handle,
	const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo,
	bool bReplicateEndAbility, bool bWasCancelled)
{
	AArenaGameState* Game = Cast<AArenaGameState>(ActorInfo->OwnerActor.Get());
	if (Game && Game->HasAuthority() && Game->IsPreparingForMatch())
	{
		Game->GetWorldTimerManager().ClearTimer(PreparationTimer);
		Game->SetPreparationEndServerTime(0.0);
		if (UArenaGlobalAbilitySystem* Global = UWorld::GetSubsystem<UArenaGlobalAbilitySystem>(Game->GetWorld()))
		{
			Global->RemoveEffectFromAll(PreparationEffect);
		}
	}

	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
}
