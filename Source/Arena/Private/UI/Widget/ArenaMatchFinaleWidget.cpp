// Copyright Ludens Studio. All Rights Reserved.

#include "UI/Widget/ArenaMatchFinaleWidget.h"

#include "ArenaLogChannels.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonSessionSubsystem.h"
#include "Components/TextBlock.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "GameState/ArenaGameState.h"
#include "Input/CommonUIInputTypes.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Kismet/GameplayStatics.h"
#include "Messaging/CommonGameDialog.h"
#include "Messaging/CommonMessagingSubsystem.h"
#include "NativeGameplayTags.h"
#include "Player/ArenaPlayerState.h"
#include "PrimaryGameLayout.h"
#include "System/ArenaRoomChatSubsystem.h"
#include "UITag.h"
#include "Widgets/CommonActivatableWidgetContainer.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaMatchFinaleWidget)

#define LOCTEXT_NAMESPACE "ArenaMatchFinale"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UI_ACTION_ESCAPE_FINALE, "UI.Action.Escape");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UI_LAYER_GAME_FINALE, "UI.Layer.Game");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UI_ACTION_FINALE_PERSONAL, "UI.Action.Finale.Personal");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UI_ACTION_FINALE_HIGHLIGHTS, "UI.Action.Finale.Highlights");

namespace ArenaMatchFinaleWidget
{
	constexpr float SampleInterval = 0.05f;

	FText IntegerText(int32 Value)
	{
		static const FNumberFormattingOptions Options = FNumberFormattingOptions::DefaultNoGrouping();
		return FText::AsNumber(Value, &Options);
	}

	ECommonInputMode BindingInputMode(const UWidget& Widget)
	{
		const UCommonUIActionRouterBase* Router = UCommonUIActionRouterBase::Get(Widget);
		const ECommonInputMode Mode = Router ? Router->GetActiveInputMode() : ECommonInputMode::All;
		// All matches either kind of binding. A chat cancellation can return focus before the router leaves Menu.
		return Mode == ECommonInputMode::All ? ECommonInputMode::Menu : Mode;
	}

	FText PlaceholderText()
	{
		return LOCTEXT("StatPlaceholder", "--");
	}

	FText TeamName(int32 TeamId)
	{
		switch (TeamId)
		{
		case ArenaMatchFinale::BlueTeamId:
			return NSLOCTEXT("ArenaMatchReport", "Cyan", "CYAN");
		case ArenaMatchFinale::RedTeamId:
			return NSLOCTEXT("ArenaMatchReport", "Orange", "ORANGE");
		default:
			return PlaceholderText();
		}
	}

	FArenaFinaleLeaders DescribeLeaders(const FArenaMatchHighlight& Highlight, int32 LocalPlayerId)
	{
		FArenaFinaleLeaders Result;
		const TArray<FArenaMatchLeader>& Leaders = Highlight.Leaders;
		if (Leaders.IsEmpty())
		{
			Result.TeamLabel = LOCTEXT("NoRecord", "NO RECORD");
			return Result;
		}

		Result.bHasRecord = true;
		Result.bTied = Leaders.Num() > 1;
		Result.bPair = Leaders.Num() == 2;
		Result.bCrossTeamTie = Result.bTied && Highlight.TeamId == INDEX_NONE;
		Result.FirstTeamId = Leaders[0].TeamId;
		Result.TeamLabel = TeamName(Highlight.TeamId);
		if (Result.bCrossTeamTie)
		{
			Result.TeamLabel = LOCTEXT("CrossTeamTie", "CROSS-TEAM TIE");
		}
		else if (Result.bTied)
		{
			Result.TeamLabel = FText::Format(LOCTEXT("SameTeamTie", "{0} • TIED"), Result.TeamLabel);
		}

		if (Result.bPair)
		{
			Result.OtherName = FText::AsCultureInvariant(Leaders[1].Name);
			Result.SecondTeamId = Leaders[1].TeamId;
		}
		else if (Leaders.Num() > 2)
		{
			Result.OtherName = FText::Format(LOCTEXT("OtherLeaders", "+ {0} OTHERS"), IntegerText(Leaders.Num() - 1));
		}

		if (LocalPlayerId != INDEX_NONE)
		{
			const int32 LocalIndex = Leaders.IndexOfByPredicate([LocalPlayerId](const FArenaMatchLeader& Leader)
			{
				return Leader.PlayerId == LocalPlayerId;
			});
			Result.bLocalFirst = LocalIndex == 0;
			Result.bLocalSecond = LocalIndex == 1 && Result.bPair;
			Result.bLocalLeader = LocalIndex != INDEX_NONE;
			if (Result.bLocalLeader)
			{
				Result.LocalRanking = Result.bTied ? LOCTEXT("TiedFirst", "TIED #1") : LOCTEXT("MatchFirst", "#1 IN MATCH");
			}
		}
		return Result;
	}

	FText OutcomeText(EArenaMatchOutcome Outcome)
	{
		switch (Outcome)
		{
		case EArenaMatchOutcome::Victory:
			return LOCTEXT("ReportVictory", "VICTORY");
		case EArenaMatchOutcome::Defeat:
			return LOCTEXT("ReportDefeat", "DEFEAT");
		default:
			return LOCTEXT("ReportDraw", "DRAW");
		}
	}

	// Distinct from INDEX_NONE ("no value") so the first refresh always writes the placeholder.
	constexpr int32 UnwrittenSeconds = MIN_int32;

	void SetTextIfChanged(UTextBlock* TextBlock, const FText& NewText)
	{
		if (TextBlock != nullptr && !TextBlock->GetText().EqualTo(NewText))
		{
			TextBlock->SetText(NewText);
		}
	}

	/** Independent of the widget so a confirmation answered after the widget is gone still leaves correctly. */
	void LeaveMatchToFrontEnd(ULocalPlayer* LocalPlayer, const TSoftObjectPtr<UWorld>& FrontEndMap)
	{
		if (LocalPlayer == nullptr)
		{
			return;
		}

		if (UGameInstance* GameInstance = LocalPlayer->GetGameInstance())
		{
			if (UCommonSessionSubsystem* SessionSubsystem = GameInstance->GetSubsystem<UCommonSessionSubsystem>())
			{
				SessionSubsystem->CleanUpSessions();
			}
		}

		if (FrontEndMap.IsNull())
		{
			UE_LOG(LogArena, Error, TEXT("Match finale exit confirmed but no FrontEndMap is configured"));
			return;
		}

		UE_LOG(LogArena, Log, TEXT("Match finale exit confirmed; opening %s"), *FrontEndMap.ToString());
		UGameplayStatics::OpenLevelBySoftObjectPtr(LocalPlayer, FrontEndMap);
	}
}

void UArenaMatchFinaleWidget::SetCueWinningTeam(int32 WinningTeamId)
{
	CueWinningTeamId = WinningTeamId;
	ResolveOutcome();
}

float UArenaMatchFinaleWidget::GetStageProgress() const
{
	const AArenaGameState* GameState = FinaleGameState.Get();
	return GameState ? GameState->GetMatchFinaleStageProgress() : 0.0f;
}

float UArenaMatchFinaleWidget::GetStageRemainingSeconds() const
{
	const AArenaGameState* GameState = FinaleGameState.Get();
	return GameState ? GameState->GetMatchFinaleStageRemainingSeconds() : 0.0f;
}

float UArenaMatchFinaleWidget::GetStageElapsedSeconds() const
{
	const AArenaGameState* GameState = FinaleGameState.Get();
	return GameState ? GameState->GetMatchFinaleStageElapsedSeconds() : 0.0f;
}

void UArenaMatchFinaleWidget::NativeConstruct()
{
	Super::NativeConstruct();

	if (!KillStatTag.IsValid())
	{
		KillStatTag = FGameplayTag::RequestGameplayTag(TEXT("Score.Elimination"), false);
	}

	if (!DeathStatTag.IsValid())
	{
		DeathStatTag = FGameplayTag::RequestGameplayTag(TEXT("Score.Death"), false);
	}

	bWidgetConstructed = true;
	bHighlightsReady = false;
	bContributionReady = false;
	bOutcomeResolved = false;
	bExitConfirmationOpen = false;
	CurrentStage = EArenaMatchFinaleStage::None;
	bResultRevealed = false;
	LastStatsSeconds = ArenaMatchFinaleWidget::UnwrittenSeconds;
	LastNextMatchSeconds = ArenaMatchFinaleWidget::UnwrittenSeconds;
	SampleClock = 0.0f;

	// Without a stage cue yet, fall back to a local lead-in measured from construction.
	const UWorld* World = GetWorld();
	RevealAtRealTime = (World ? World->GetRealTimeSeconds() : 0.0) + ResultRevealDelaySeconds;

	SuppressOtherUI();

	if (UCommonUIActionRouterBase* Router = UCommonUIActionRouterBase::Get(*this))
	{
		InputModeChangedHandle = Router->OnActiveInputModeChanged().AddUObject(this, &ThisClass::HandleInputModeChanged);
	}

	RegisterEscapeBinding();
	BindFinaleGameState();
	ResolveOutcome();
	RefreshTexts();
}

void UArenaMatchFinaleWidget::NativeDestruct()
{
	ReleaseFinaleUI();

	Super::NativeDestruct();
}

void UArenaMatchFinaleWidget::ReleaseFinaleUI()
{
	bWidgetConstructed = false;
	UpdateReportBindings();
	UnbindFinaleGameState();

	if (UCommonUIActionRouterBase* Router = UCommonUIActionRouterBase::Get(*this))
	{
		Router->OnActiveInputModeChanged().Remove(InputModeChangedHandle);
	}

	InputModeChangedHandle.Reset();
	UnregisterEscapeBinding();
	RestoreSuppressedUI();
}

void UArenaMatchFinaleWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	if (!bWidgetConstructed)
	{
		return;
	}

	Super::NativeTick(MyGeometry, InDeltaTime);

	SampleClock -= InDeltaTime;
	if (SampleClock > 0.0f)
	{
		return;
	}
	SampleClock = ArenaMatchFinaleWidget::SampleInterval;

	if (!FinaleGameState.IsValid())
	{
		BindFinaleGameState();
	}

	// Pick up widgets that were added to the viewport after the finale started.
	SuppressOtherUI();

	// The replicated data can arrive after the stage cue, and may override the winner from the MatchDecided cue.
	ResolveOutcome();

	if (!bResultRevealed)
	{
		const UWorld* World = GetWorld();
		if (World != nullptr && World->GetRealTimeSeconds() >= RevealAtRealTime)
		{
			TryRevealResult(false);
		}
	}

	RefreshTexts();
}

void UArenaMatchFinaleWidget::BindFinaleGameState()
{
	if (FinaleGameState.IsValid())
	{
		return;
	}

	const UWorld* World = GetWorld();
	AArenaGameState* GameState = World ? World->GetGameState<AArenaGameState>() : nullptr;
	if (GameState == nullptr)
	{
		return;
	}

	FinaleGameState = GameState;
	StageChangedHandle = GameState->OnMatchFinaleStageChanged.AddUObject(this, &ThisClass::HandleStageChanged);

	if (GameState->GetMatchFinaleStage() != EArenaMatchFinaleStage::None)
	{
		ApplyStage(GameState->GetMatchFinaleStage(), CurrentStage, true);
	}
}

void UArenaMatchFinaleWidget::UnbindFinaleGameState()
{
	if (AArenaGameState* GameState = FinaleGameState.Get())
	{
		GameState->OnMatchFinaleStageChanged.Remove(StageChangedHandle);
	}

	StageChangedHandle.Reset();
	FinaleGameState.Reset();
}

void UArenaMatchFinaleWidget::HandleStageChanged(EArenaMatchFinaleStage NewStage, EArenaMatchFinaleStage OldStage)
{
	// Use the screen's own previous stage: it may have skipped stages the GameState went through.
	ApplyStage(NewStage, CurrentStage, false);
}

void UArenaMatchFinaleWidget::ApplyStage(EArenaMatchFinaleStage NewStage, EArenaMatchFinaleStage OldStage, bool bSnap)
{
	if (NewStage == CurrentStage)
	{
		return;
	}

	CurrentStage = NewStage;
	LastStatsSeconds = ArenaMatchFinaleWidget::UnwrittenSeconds;
	LastNextMatchSeconds = ArenaMatchFinaleWidget::UnwrittenSeconds;

	ResolveOutcome();
	UpdateRevealSchedule();
	RefreshTexts();

	OnFinaleStageChanged(NewStage, OldStage, bSnap);
	UpdateReportBindings();

	if (NewStage == EArenaMatchFinaleStage::None)
	{
		// End immediately even if a viewport or a looping notify still retains the Slate widget this frame.
		ReleaseFinaleUI();
		RemoveFromParent();
		return;
	}

	if (!bResultRevealed && NewStage > EArenaMatchFinaleStage::Result)
	{
		TryRevealResult(true);
	}
}

void UArenaMatchFinaleWidget::ResolveOutcome()
{
	const int32 WinningTeamId = GetWinningTeamId();
	if (WinningTeamId == INDEX_NONE)
	{
		return;
	}

	EArenaMatchOutcome NewOutcome = EArenaMatchOutcome::Draw;
	if (WinningTeamId > 0)
	{
		const AArenaPlayerState* PlayerState = GetOwningPlayerState<AArenaPlayerState>();
		const int32 LocalTeamId = PlayerState ? PlayerState->GetTeamId() : INDEX_NONE;
		if (LocalTeamId == INDEX_NONE)
		{
			// Spectators and unassigned players have no side; show the neutral variant.
			NewOutcome = EArenaMatchOutcome::Draw;
		}
		else
		{
			NewOutcome = LocalTeamId == WinningTeamId ? EArenaMatchOutcome::Victory : EArenaMatchOutcome::Defeat;
		}
	}

	if (!bOutcomeResolved || NewOutcome != Outcome)
	{
		Outcome = NewOutcome;
		bOutcomeResolved = true;
		OnOutcomeResolved(Outcome);
	}
}

void UArenaMatchFinaleWidget::UpdateRevealSchedule()
{
	if (bResultRevealed || CurrentStage != EArenaMatchFinaleStage::Result)
	{
		return;
	}

	const UWorld* World = GetWorld();
	if (World == nullptr)
	{
		return;
	}

	// Measure the lead-in from when the stage began so a screen created after the stage cue still reveals on time.
	const AArenaGameState* GameState = FinaleGameState.Get();
	const float ElapsedSeconds = GameState != nullptr ? GameState->GetMatchFinaleStageElapsedSeconds() : 0.0f;
	RevealAtRealTime = World->GetRealTimeSeconds() + FMath::Max(0.0f, ResultRevealDelaySeconds - ElapsedSeconds);
}

void UArenaMatchFinaleWidget::TryRevealResult(bool bSnap)
{
	if (bResultRevealed || !bOutcomeResolved)
	{
		return;
	}

	bResultRevealed = true;
	OnResultRevealed(Outcome, bSnap);
}

void UArenaMatchFinaleWidget::RefreshTexts()
{
	using namespace ArenaMatchFinaleWidget;

	const AArenaGameState* GameState = FinaleGameState.Get();
	const FArenaMatchFinaleData* FinaleData = GameState != nullptr && GameState->GetMatchFinaleData().bActive ? &GameState->GetMatchFinaleData() : nullptr;

	SetTextIfChanged(BlueScoreText, FinaleData ? IntegerText(FinaleData->BlueScore) : PlaceholderText());
	SetTextIfChanged(RedScoreText, FinaleData ? IntegerText(FinaleData->RedScore) : PlaceholderText());
	SetTextIfChanged(ReportOutcome, bOutcomeResolved ? OutcomeText(Outcome) : PlaceholderText());

	const AArenaPlayerState* PlayerState = GetOwningPlayerState<AArenaPlayerState>();
	const int32 LocalPlayerId = PlayerState ? PlayerState->GetPlayerId() : INDEX_NONE;
	if (FinaleData && (!bHighlightsReady || ReportPlayerId != LocalPlayerId))
	{
		RefreshHighlights(*FinaleData, LocalPlayerId);
	}

	if (PlayerState != nullptr && KillStatTag.IsValid() && DeathStatTag.IsValid())
	{
		const int32 Kills = FMath::Max(0, PlayerState->GetStatTagStackCount(KillStatTag));
		const int32 Deaths = FMath::Max(0, PlayerState->GetStatTagStackCount(DeathStatTag));
		const int32 TeamId = PlayerState->GetTeamId();
		int32 TeamEliminations = 0;
		if (FinaleData)
		{
			if (TeamId == ArenaMatchFinale::BlueTeamId)
			{
				TeamEliminations = FinaleData->BlueEliminations;
			}
			else if (TeamId == ArenaMatchFinale::RedTeamId)
			{
				TeamEliminations = FinaleData->RedEliminations;
			}
		}

		static const FGameplayTag DirectHits = FGameplayTag::RequestGameplayTag(TEXT("Score.DirectHit"));
		static const FGameplayTag TeamKills = FGameplayTag::RequestGameplayTag(TEXT("Score.FriendlyKill"));
		SetTextIfChanged(ReportPlayerName, FText::AsCultureInvariant(PlayerState->GetPlayerName()));
		SetTextIfChanged(DirectHitsText, IntegerText(PlayerState->GetStatTagStackCount(DirectHits)));
		const int32 FriendlyKills = PlayerState->GetStatTagStackCount(TeamKills);
		SetTextIfChanged(TeamKillsText, IntegerText(FriendlyKills));
		RefreshContribution(TeamId, Kills, TeamEliminations, FriendlyKills);
		static const FNumberFormattingOptions ShareFormat = FNumberFormattingOptions().SetMaximumFractionalDigits(0);
		SetTextIfChanged(KillShareText, TeamEliminations > 0
			? FText::AsPercent(static_cast<double>(Kills) / TeamEliminations, &ShareFormat)
			: PlaceholderText());

		FNumberFormattingOptions RatioOptions = FNumberFormattingOptions::DefaultNoGrouping();
		RatioOptions.SetMinimumFractionalDigits(2);
		RatioOptions.SetMaximumFractionalDigits(2);
		RatioOptions.SetRoundingMode(ERoundingMode::HalfFromZero);

		SetTextIfChanged(KillsText, IntegerText(Kills));
		SetTextIfChanged(DeathsText, IntegerText(Deaths));
		SetTextIfChanged(KDText, FText::AsNumber(static_cast<double>(Kills) / FMath::Max(1, Deaths), &RatioOptions));
	}
	else
	{
		SetTextIfChanged(KillsText, PlaceholderText());
		SetTextIfChanged(DeathsText, PlaceholderText());
		SetTextIfChanged(KDText, PlaceholderText());
		SetTextIfChanged(ReportPlayerName, PlaceholderText());
		SetTextIfChanged(DirectHitsText, PlaceholderText());
		SetTextIfChanged(TeamKillsText, PlaceholderText());
		SetTextIfChanged(KillShareText, PlaceholderText());
		RefreshContribution(INDEX_NONE, 0, 0, 0);
	}

	RefreshCountdowns();
}

void UArenaMatchFinaleWidget::RefreshHighlights(const FArenaMatchFinaleData& Data, int32 LocalPlayerId)
{
	using namespace ArenaMatchFinaleWidget;

	bHighlightsReady = true;
	ReportPlayerId = LocalPlayerId;
	SetTextIfChanged(ReportBlueScore, IntegerText(Data.BlueScore));
	SetTextIfChanged(ReportRedScore, IntegerText(Data.RedScore));
	const int32 ScoreTotal = Data.BlueScore + Data.RedScore;
	BlueScoreShare = ScoreTotal > 0 ? static_cast<float>(Data.BlueScore) / ScoreTotal : 0.5f;
	MatchSize = FText::Format(LOCTEXT("MatchSize", "{0}V{1} // MATCH FINALE"), IntegerText(Data.BluePlayers), IntegerText(Data.RedPlayers));

	auto SetLeader = [LocalPlayerId](const FArenaMatchHighlight& Highlight, UTextBlock* Name, UTextBlock* Count)
	{
		SetTextIfChanged(Name, Highlight.Leaders.IsEmpty()
			? LOCTEXT("NoHighlight", "NONE") : FText::AsCultureInvariant(Highlight.Leaders[0].Name));
		SetTextIfChanged(Count, IntegerText(Highlight.Count));
		return DescribeLeaders(Highlight, LocalPlayerId);
	};

	KillLeaders = SetLeader(Data.MostKills, KillsLeaderName, KillsLeaderCount);
	DirectLeaders = SetLeader(Data.MostDirectHits, DirectLeaderName, DirectLeaderCount);
	FriendlyLeaders = SetLeader(Data.MostTeamKills, FriendlyLeaderName, FriendlyLeaderCount);

	// Only enemy eliminations and direct hits count towards the personal achievement summary.
	const int32 Leads = int32(KillLeaders.bLocalLeader) + int32(DirectLeaders.bLocalLeader);
	const int32 Ties = int32(KillLeaders.bLocalLeader && KillLeaders.bTied) + int32(DirectLeaders.bLocalLeader && DirectLeaders.bTied);
	if (Leads == 0)
	{
		PersonalStanding = FText::GetEmpty();
		HighlightStanding = FText::GetEmpty();
	}
	else if (Ties > 0)
	{
		PersonalStanding = FText::Format(LOCTEXT("LeadingTied", "LEADING {0} ({1} TIED)"), IntegerText(Leads), IntegerText(Ties));
		HighlightStanding = FText::Format(LOCTEXT("MatchLeadingTied", "YOU LEAD {0} {0}|plural(one=CATEGORY,other=CATEGORIES) ({1} TIED)"), Leads, Ties);
	}
	else
	{
		PersonalStanding = FText::Format(LOCTEXT("Leading", "LEADING {0}"), IntegerText(Leads));
		HighlightStanding = FText::Format(LOCTEXT("MatchLeading", "YOU LEAD {0} {0}|plural(one=CATEGORY,other=CATEGORIES)"), Leads);
	}
	OnHighlightsReady(Data.MostKills.TeamId, Data.MostDirectHits.TeamId, Data.MostTeamKills.TeamId);
}

void UArenaMatchFinaleWidget::RefreshContribution(int32 TeamId, int32 Kills, int32 TeamEliminations, int32 TeamKills)
{
	using namespace ArenaMatchFinaleWidget;

	if (bContributionReady && ReportTeamId == TeamId && ReportKills == Kills
		&& ReportTeamEliminations == TeamEliminations && ReportTeamKills == TeamKills)
	{
		return;
	}

	bContributionReady = true;
	ReportTeamId = TeamId;
	ReportKills = Kills;
	ReportTeamEliminations = TeamEliminations;
	ReportTeamKills = TeamKills;
	const bool bHasTeam = TeamId == ArenaMatchFinale::BlueTeamId || TeamId == ArenaMatchFinale::RedTeamId;
	const float Share = TeamEliminations > 0 ? static_cast<float>(Kills) / TeamEliminations : 0.0f;
	const FText Contribution = bHasTeam
		? FText::Format(LOCTEXT("PersonalEliminations", "{0} / {1}"), IntegerText(Kills), IntegerText(TeamEliminations))
		: PlaceholderText();
	const FText FriendlyStatus = TeamKills > 0 ? LOCTEXT("FriendlyFire", "FRIENDLY FIRE") : LOCTEXT("CleanPlay", "NO TEAMKILLS");
	OnPersonalReportChanged(TeamId, Share, TeamEliminations, Contribution, TeamName(TeamId),
		bHasTeam ? FriendlyStatus : FText::GetEmpty(), TeamKills > 0);
}

void UArenaMatchFinaleWidget::RefreshCountdowns()
{
	using namespace ArenaMatchFinaleWidget;

	const AArenaGameState* GameState = FinaleGameState.Get();
	const float RemainingSeconds = GameState ? GameState->GetMatchFinaleStageRemainingSeconds() : 0.0f;

	// Both stages share the same countdown row in the statistics screen.
	const int32 StatsSeconds = GameState && CurrentStage == EArenaMatchFinaleStage::PlayerStats
		? FMath::CeilToInt(RemainingSeconds + GameState->GetMatchFinaleData().LobbyReturnSeconds) : INDEX_NONE;
	if (StatsSeconds != LastStatsSeconds)
	{
		LastStatsSeconds = StatsSeconds;
		SetTextIfChanged(StatsCountdownText, StatsSeconds == INDEX_NONE ? PlaceholderText() : IntegerText(StatsSeconds));
	}

	const int32 NextMatchSeconds = GameState && CurrentStage == EArenaMatchFinaleStage::NextMatch
		? FMath::CeilToInt(RemainingSeconds) : INDEX_NONE;
	if (NextMatchSeconds != LastNextMatchSeconds)
	{
		static const FNumberFormattingOptions SecondsFormat = FNumberFormattingOptions().SetMinimumIntegralDigits(2);
		LastNextMatchSeconds = NextMatchSeconds;
		SetTextIfChanged(NextMatchCountdownText, NextMatchSeconds == INDEX_NONE
			? PlaceholderText()
			: FText::AsNumber(NextMatchSeconds, &SecondsFormat));
	}
}

void UArenaMatchFinaleWidget::SuppressOtherUI()
{
	UWorld* World = GetWorld();
	if (World == nullptr)
	{
		return;
	}

	if (!bUISuppressed)
	{
		bUISuppressed = true;
		if (APlayerController* PlayerController = GetOwningPlayer())
		{
			if (AHUD* HUD = PlayerController->GetHUD())
			{
				SuppressedHUD = HUD;
				bSavedShowHUD = HUD->bShowHUD;
				HUD->bShowHUD = false;
			}
		}
	}

	// Hide the in-game HUD layer but keep menu, game-menu and modal layers so the scoreboard and dialogs stay usable.
	if (UPrimaryGameLayout* RootLayout = UPrimaryGameLayout::GetPrimaryGameLayout(GetOwningPlayer()))
	{
		SuppressWidget(RootLayout->GetLayerWidget(TAG_UI_LAYER_GAME_FINALE));
	}

	TArray<UUserWidget*> ViewportWidgets;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, ViewportWidgets, UUserWidget::StaticClass(), false);
	for (UUserWidget* Widget : ViewportWidgets)
	{
		if (Widget == nullptr || Widget == this || !Widget->IsInViewport())
		{
			continue;
		}

		if (Widget->IsA<UPrimaryGameLayout>() || Widget->IsA<UArenaMatchFinaleWidget>())
		{
			continue;
		}

		SuppressWidget(Widget);
	}
}

void UArenaMatchFinaleWidget::SuppressWidget(UWidget* Widget)
{
	if (Widget == nullptr)
	{
		return;
	}

	const bool bAlreadyTracked = SuppressedWidgets.ContainsByPredicate([Widget](const FSuppressedWidget& Entry)
	{
		return Entry.Widget.Get() == Widget;
	});

	if (!bAlreadyTracked)
	{
		FSuppressedWidget& Entry = SuppressedWidgets.AddDefaulted_GetRef();
		Entry.Widget = Widget;
		Entry.OriginalVisibility = Widget->GetVisibility();
	}

	// Widgets may try to show themselves again; keep them collapsed without overwriting the saved visibility.
	if (Widget->GetVisibility() != ESlateVisibility::Collapsed)
	{
		Widget->SetVisibility(ESlateVisibility::Collapsed);
	}
}

void UArenaMatchFinaleWidget::RestoreSuppressedUI()
{
	if (!bUISuppressed)
	{
		return;
	}

	for (const FSuppressedWidget& Entry : SuppressedWidgets)
	{
		if (UWidget* Widget = Entry.Widget.Get())
		{
			Widget->SetVisibility(Entry.OriginalVisibility);
		}
	}
	SuppressedWidgets.Reset();

	if (AHUD* HUD = SuppressedHUD.Get())
	{
		HUD->bShowHUD = bSavedShowHUD;
	}
	SuppressedHUD.Reset();
	bUISuppressed = false;
}

void UArenaMatchFinaleWidget::UpdateReportBindings()
{
	const bool bReport = CurrentStage == EArenaMatchFinaleStage::PlayerStats || CurrentStage == EArenaMatchFinaleStage::NextMatch;
	const bool bCanReview = bReport && bWidgetConstructed && !bExitConfirmationOpen;
	auto Update = [this, bCanReview](FUIActionBindingHandle& Handle, FGameplayTag Tag, bool bHighlights)
	{
		// Rebuild on input mode changes as well as stage changes. The router only accepts matching bindings.
		if (Handle.IsValid())
		{
			Handle.Unregister();
			RemoveActionBinding(Handle);
			Handle = FUIActionBindingHandle();
		}

		if (bCanReview)
		{
			FBindUIActionArgs Args(FUIActionTag::ConvertChecked(Tag), true,
				FSimpleDelegate::CreateUObject(this, &ThisClass::SelectReportPage, bHighlights));
			Args.bIsPersistent = true;
			Args.InputMode = ArenaMatchFinaleWidget::BindingInputMode(*this);
			Args.bConsumeInput = false;
			Handle = RegisterUIActionBinding(Args);
		}
	};
	Update(PersonalPageBinding, TAG_UI_ACTION_FINALE_PERSONAL, false);
	Update(HighlightsPageBinding, TAG_UI_ACTION_FINALE_HIGHLIGHTS, true);
}

void UArenaMatchFinaleWidget::SelectReportPage(bool bHighlights)
{
	const UArenaRoomChatSubsystem* Chat = ULocalPlayer::GetSubsystem<UArenaRoomChatSubsystem>(GetOwningLocalPlayer());
	if (!bWidgetConstructed || bExitConfirmationOpen || (Chat && Chat->IsEditing()))
	{
		return;
	}

	if (CurrentStage == EArenaMatchFinaleStage::PlayerStats || CurrentStage == EArenaMatchFinaleStage::NextMatch)
	{
		OnReportPageSelected(bHighlights);
	}
}

void UArenaMatchFinaleWidget::RegisterEscapeBinding()
{
	if (EscapeBindingHandle.IsValid())
	{
		return;
	}

	// Persistent bindings are routed before the activatable tree, so ESC reaches the finale instead of
	// opening the pause menu from the hidden HUD layout. Displayed persistent actions skip the reachability check.
	FBindUIActionArgs BindArgs(FUIActionTag::ConvertChecked(TAG_UI_ACTION_ESCAPE_FINALE), true, FSimpleDelegate::CreateUObject(this, &ThisClass::HandleEscapeAction));
	BindArgs.bIsPersistent = true;
	BindArgs.InputMode = ArenaMatchFinaleWidget::BindingInputMode(*this);
	EscapeBindingHandle = RegisterUIActionBinding(BindArgs);
}

void UArenaMatchFinaleWidget::UnregisterEscapeBinding()
{
	if (EscapeBindingHandle.IsValid())
	{
		// RemoveActionBinding alone only detaches the handle; unregister so the action can be bound again later.
		EscapeBindingHandle.Unregister();
		RemoveActionBinding(EscapeBindingHandle);
	}
	EscapeBindingHandle = FUIActionBindingHandle();
}

void UArenaMatchFinaleWidget::HandleInputModeChanged(ECommonInputMode InputMode)
{
	if (bWidgetConstructed && !bExitConfirmationOpen)
	{
		UnregisterEscapeBinding();
		RegisterEscapeBinding();
		UpdateReportBindings();
	}
}

void UArenaMatchFinaleWidget::HandleEscapeAction()
{
	// Keep the exit action available whenever the finale's input hints are visible.
	if (CurrentStage == EArenaMatchFinaleStage::None || bExitConfirmationOpen)
	{
		return;
	}

	ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	UCommonMessagingSubsystem* Messaging = LocalPlayer ? LocalPlayer->GetSubsystem<UCommonMessagingSubsystem>() : nullptr;
	if (Messaging == nullptr)
	{
		UE_LOG(LogArena, Warning, TEXT("Match finale cannot show the exit confirmation: no messaging subsystem"));
		return;
	}

	// Let the dialog receive ESC as its own back action while it is open.
	bExitConfirmationOpen = true;
	UpdateReportBindings();
	UnregisterEscapeBinding();

	UCommonGameDialogDescriptor* Descriptor = UCommonGameDialogDescriptor::CreateConfirmationYesNo(
		LOCTEXT("ExitGameHeader", "Exit Game"),
		LOCTEXT("ExitGameBody", "Leave the match and return to the main menu?"));

	TWeakObjectPtr<UArenaMatchFinaleWidget> WeakThis(this);
	TWeakObjectPtr<ULocalPlayer> WeakLocalPlayer(LocalPlayer);
	const TSoftObjectPtr<UWorld> MapToOpen = FrontEndMap;
	Messaging->ShowConfirmation(Descriptor, FCommonMessagingResultDelegate::CreateLambda(
		[WeakThis, WeakLocalPlayer, MapToOpen](ECommonMessagingResult Result)
		{
			if (UArenaMatchFinaleWidget* Widget = WeakThis.Get())
			{
				Widget->HandleExitConfirmationResult(Result);
			}

			if (Result == ECommonMessagingResult::Confirmed)
			{
				ArenaMatchFinaleWidget::LeaveMatchToFrontEnd(WeakLocalPlayer.Get(), MapToOpen);
			}
		}));
}

void UArenaMatchFinaleWidget::HandleExitConfirmationResult(ECommonMessagingResult Result)
{
	bExitConfirmationOpen = false;
	if (Result != ECommonMessagingResult::Confirmed && bWidgetConstructed)
	{
		RegisterEscapeBinding();
		UpdateReportBindings();
	}
}

int32 UArenaMatchFinaleWidget::GetWinningTeamId() const
{
	const AArenaGameState* GameState = FinaleGameState.Get();
	if (GameState != nullptr && GameState->GetMatchFinaleData().bActive)
	{
		return FMath::Max(0, GameState->GetMatchFinaleData().WinningTeamId);
	}

	return CueWinningTeamId == INDEX_NONE ? INDEX_NONE : FMath::Max(0, CueWinningTeamId);
}

int32 UArenaMatchFinaleWidget::GetLocalTeamId() const
{
	const APlayerController* PlayerController = GetOwningPlayer();
	const AArenaPlayerState* PlayerState = PlayerController != nullptr
		? PlayerController->GetPlayerState<AArenaPlayerState>()
		: nullptr;
	return PlayerState != nullptr ? PlayerState->GetTeamId() : INDEX_NONE;
}

#undef LOCTEXT_NAMESPACE
