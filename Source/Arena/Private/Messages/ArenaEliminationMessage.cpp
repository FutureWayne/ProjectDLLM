// Copyright Ludens Studio. All Rights Reserved.

#include "Messages/ArenaEliminationMessage.h"

#include "AbilitySystem/ArenaHealthSet.h"
#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/Pawn.h"
#include "GameState/ArenaGameState.h"
#include "GameplayEffect.h"
#include "Messages/ArenaVerbMessageHelpers.h"
#include "Player/ArenaPlayerState.h"
#include "Teams/ArenaTeamSubsystem.h"

UE_DEFINE_GAMEPLAY_TAG(TAG_Arena_Elimination_Settled, "Arena.Elimination.Settled");

void FArenaEliminationMessage::Publish(APawn* VictimPawn, AActor* DamageInstigator, const FGameplayEffectSpec& Damage)
{
	if (!IsValid(VictimPawn) || !VictimPawn->HasAuthority())
	{
		return;
	}

	UWorld* World = VictimPawn->GetWorld();
	AArenaPlayerState* Target = VictimPawn->GetPlayerState<AArenaPlayerState>();
	const AArenaGameState* Game = World ? World->GetGameState<AArenaGameState>() : nullptr;
	const UArenaGamePhaseSubsystem* Phases = UWorld::GetSubsystem<UArenaGamePhaseSubsystem>(World);
	if (!IsValid(Target) || !Game || World->bIsTearingDown || World->IsInSeamlessTravel() ||
		Game->GetMatchFinaleData().bActive || Game->GetMatchFinaleStage() != EArenaMatchFinaleStage::None ||
		!Phases || !Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing"))))
	{
		return;
	}

	FArenaEliminationMessage Message;
	Message.Victim = VictimPawn;
	Message.VictimState = Target;

	// A projectile can outlive the attacking pawn. Its PlayerState still owns the source ASC.
	AArenaPlayerState* Source = Cast<AArenaPlayerState>(UArenaVerbMessageHelpers::GetPlayerStateFromObject(DamageInstigator));
	const UArenaTeamSubsystem* Teams = World->GetSubsystem<UArenaTeamSubsystem>();
	FGameplayTagContainer DamageTags;
	Damage.GetAllAssetTags(DamageTags);
	if (IsValid(Source) && Source != Target && Source->GetWorld() == World && Teams &&
		Teams->CompareTeams(Source, Target) == EArenaTeamComparison::DifferentTeams &&
		!DamageTags.HasTag(TAG_Gameplay_DamageSelfDestruct) && !DamageTags.HasTag(TAG_Gameplay_FellOutOfWorld))
	{
		Message.Killer = Source;
	}

	UGameplayMessageSubsystem::Get(World).BroadcastMessage(TAG_Arena_Elimination_Settled, Message);
}
