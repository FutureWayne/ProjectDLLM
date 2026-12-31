// Copyright Ludens Studio. All Rights Reserved.

#include "GameState/ArenaMatchFinaleTypes.h"

#include "GameFramework/GameStateBase.h"
#include "NativeGameplayTags.h"
#include "Player/ArenaPlayerState.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaMatchFinaleTypes)

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GameplayCue_MatchFinale_Result, "GameplayCue.UserMessage.MatchFinale.Result");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GameplayCue_MatchFinale_FinalScore, "GameplayCue.UserMessage.MatchFinale.FinalScore");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GameplayCue_MatchFinale_PlayerStats, "GameplayCue.UserMessage.MatchFinale.PlayerStats");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GameplayCue_MatchFinale_NextMatch, "GameplayCue.UserMessage.MatchFinale.NextMatch");

void FArenaMatchHighlight::Consider(const FArenaMatchLeader& Player, int32 Value)
{
	if (Value <= 0 || Value < Count)
	{
		return;
	}

	if (Value > Count)
	{
		Leaders.Reset();
		TeamId = Player.TeamId;
		Count = Value;
	}
	else if (TeamId != Player.TeamId)
	{
		TeamId = INDEX_NONE;
	}

	Leaders.Add(Player);
}

void FArenaMatchFinaleData::CaptureHighlights(const AGameStateBase& GameState)
{
	BluePlayers = 0;
	RedPlayers = 0;
	BlueEliminations = 0;
	RedEliminations = 0;
	MostKills = FArenaMatchHighlight();
	MostDirectHits = FArenaMatchHighlight();
	MostTeamKills = FArenaMatchHighlight();

	const FGameplayTag Kills = FGameplayTag::RequestGameplayTag(TEXT("Score.Elimination"));
	const FGameplayTag DirectHits = FGameplayTag::RequestGameplayTag(TEXT("Score.DirectHit"));
	const FGameplayTag TeamKills = FGameplayTag::RequestGameplayTag(TEXT("Score.FriendlyKill"));
	for (const APlayerState* Entry : GameState.PlayerArray)
	{
		const AArenaPlayerState* Player = Cast<AArenaPlayerState>(Entry);
		if (!IsValid(Player) || Player->IsOnlyASpectator() || Player->IsInactive())
		{
			continue;
		}

		const int32 TeamId = Player->GetTeamId();
		if (TeamId != ArenaMatchFinale::BlueTeamId && TeamId != ArenaMatchFinale::RedTeamId)
		{
			continue;
		}

		int32& TeamPlayers = TeamId == ArenaMatchFinale::BlueTeamId ? BluePlayers : RedPlayers;
		++TeamPlayers;
		const int32 Eliminations = Player->GetStatTagStackCount(Kills);
		int32& TeamTotal = TeamId == ArenaMatchFinale::BlueTeamId ? BlueEliminations : RedEliminations;
		TeamTotal += Eliminations;
		const FArenaMatchLeader Participant{Player->GetPlayerName(), Player->GetPlayerId(), TeamId};
		MostKills.Consider(Participant, Eliminations);
		MostDirectHits.Consider(Participant, Player->GetStatTagStackCount(DirectHits));
		MostTeamKills.Consider(Participant, Player->GetStatTagStackCount(TeamKills));
	}

	auto ByName = [](const FArenaMatchLeader& A, const FArenaMatchLeader& B)
	{
		const int32 Order = A.Name.Compare(B.Name);
		return Order != 0 ? Order < 0 : A.PlayerId < B.PlayerId;
	};
	MostKills.Leaders.Sort(ByName);
	MostDirectHits.Leaders.Sort(ByName);
	MostTeamKills.Leaders.Sort(ByName);
}

float FArenaMatchFinaleTiming::GetStageSeconds(EArenaMatchFinaleStage Stage) const
{
	switch (Stage)
	{
	case EArenaMatchFinaleStage::Result:
		return ResultSeconds;
	case EArenaMatchFinaleStage::FinalScore:
		return FinalScoreSeconds;
	case EArenaMatchFinaleStage::PlayerStats:
		return PlayerStatsSeconds;
	case EArenaMatchFinaleStage::NextMatch:
		return NextMatchSeconds;
	default:
		return 0.0f;
	}
}

FGameplayTag ArenaMatchFinale::GetStageCueTag(EArenaMatchFinaleStage Stage)
{
	switch (Stage)
	{
	case EArenaMatchFinaleStage::Result:
		return TAG_GameplayCue_MatchFinale_Result;
	case EArenaMatchFinaleStage::FinalScore:
		return TAG_GameplayCue_MatchFinale_FinalScore;
	case EArenaMatchFinaleStage::PlayerStats:
		return TAG_GameplayCue_MatchFinale_PlayerStats;
	case EArenaMatchFinaleStage::NextMatch:
		return TAG_GameplayCue_MatchFinale_NextMatch;
	default:
		return FGameplayTag();
	}
}

EArenaMatchFinaleStage ArenaMatchFinale::GetStageFromCueTag(const FGameplayTag& CueTag)
{
	if (CueTag == TAG_GameplayCue_MatchFinale_Result)
	{
		return EArenaMatchFinaleStage::Result;
	}

	if (CueTag == TAG_GameplayCue_MatchFinale_FinalScore)
	{
		return EArenaMatchFinaleStage::FinalScore;
	}

	if (CueTag == TAG_GameplayCue_MatchFinale_PlayerStats)
	{
		return EArenaMatchFinaleStage::PlayerStats;
	}

	if (CueTag == TAG_GameplayCue_MatchFinale_NextMatch)
	{
		return EArenaMatchFinaleStage::NextMatch;
	}

	return EArenaMatchFinaleStage::None;
}
