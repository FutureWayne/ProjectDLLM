// Copyright Ludens Studio. All Rights Reserved.

#include "Actor/ArenaRespawnGate.h"

#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameState/ArenaGameState.h"
#include "Player/ArenaPlayerState.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaRespawnGate)

void AArenaRespawnGate::BeginPlay()
{
	Super::BeginPlay();

	if (AArenaGameState* Game = GetWorld()->GetGameState<AArenaGameState>())
	{
		Game->WhenLocalPlayPhaseStarts(FSimpleDelegate::CreateUObject(this, &ThisClass::OpenGate));
	}
}

void AArenaRespawnGate::OpenGate()
{
	AArenaGameState* Game = GetWorld()->GetGameState<AArenaGameState>();
	if (!Game || bOpen || (!HasActorBegunPlay() && !IsActorBeginningPlay()))
	{
		return;
	}

	bOpen = true;
	Game->OnRosterChanged.AddUObject(this, &ThisClass::HandleRosterChanged);
	for (APlayerState* Player : Game->PlayerArray)
	{
		HandleRosterChanged(Player, true);
	}
	OnGateOpened();
}

void AArenaRespawnGate::HandleRosterChanged(APlayerState* Player, bool bAdded)
{
	AArenaPlayerState* Member = Cast<AArenaPlayerState>(Player);
	if (!Member)
	{
		return;
	}

	// The player state survives respawns. A replicated pawn may spawn before it knows its team.
	if (bAdded)
	{
		Member->OnPawnSet.AddUniqueDynamic(this, &ThisClass::HandlePawnSet);
		Member->GetTeamChangedDelegateChecked().AddUniqueDynamic(this, &ThisClass::HandleTeamChanged);
	}
	else
	{
		Member->OnPawnSet.RemoveDynamic(this, &ThisClass::HandlePawnSet);
		Member->GetTeamChangedDelegateChecked().RemoveDynamic(this, &ThisClass::HandleTeamChanged);
	}
	UpdatePassage(Member->GetPawn(), bAdded ? Member->GetTeamId() : INDEX_NONE);
}

void AArenaRespawnGate::HandlePawnSet(APlayerState* Player, APawn* NewPawn, APawn* OldPawn)
{
	UpdatePassage(OldPawn, INDEX_NONE);
	UpdatePassage(NewPawn, CastChecked<AArenaPlayerState>(Player)->GetTeamId());
}

void AArenaRespawnGate::HandleTeamChanged(UObject* TeamAgent, int32 OldTeamId, int32 NewTeamId)
{
	UpdatePassage(CastChecked<AArenaPlayerState>(TeamAgent)->GetPawn(), NewTeamId);
}

void AArenaRespawnGate::UpdatePassage(APawn* Pawn, int32 TeamId)
{
	if (!IsValid(Pawn))
	{
		return;
	}

	// Never toggle a shared collision channel when two players straddle the same doorway.
	if (bOpen && TeamId != INDEX_NONE && TeamId == TeamID)
	{
		Pawn->MoveIgnoreActorAdd(this);
	}
	else
	{
		Pawn->MoveIgnoreActorRemove(this);
	}
}

void AArenaRespawnGate::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bOpen = false;
	if (AArenaGameState* Game = GetWorld()->GetGameState<AArenaGameState>())
	{
		Game->OnRosterChanged.RemoveAll(this);
		for (APlayerState* Player : Game->PlayerArray)
		{
			HandleRosterChanged(Player, false);
		}
	}
	Super::EndPlay(EndPlayReason);
}
