// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaCreditsWidget.h"

#include "Components/ScrollBox.h"
#include "Input/CommonUIInputTypes.h"
#include "Input/Events.h"

#define LOCTEXT_NAMESPACE "ArenaCredits"

void FArenaCreditsPlayback::Start(float StartHoldSeconds)
{
	Position = 0.0f;
	StartRemaining = FMath::Max(0.0f, StartHoldSeconds);
	TimeAtEnd = 0.0f;
	bPaused = false;
}

void FArenaCreditsPlayback::Browse(float Delta, float EndPosition)
{
	bPaused = true;
	StartRemaining = 0.0f;
	const float CurrentPosition = FMath::Clamp(Position, 0.0f, EndPosition);
	Position = FMath::Clamp(CurrentPosition + Delta, 0.0f, EndPosition);
	if (CurrentPosition < EndPosition || Position < EndPosition)
	{
		TimeAtEnd = 0.0f;
	}
}

bool FArenaCreditsPlayback::Advance(float DeltaSeconds, float EndPosition, float Speed, float EndHoldSeconds)
{
	if (bPaused)
	{
		return false;
	}

	// Carry the unused part of the frame across both hold boundaries.
	const float Wait = FMath::Min(StartRemaining, DeltaSeconds);
	StartRemaining -= Wait;
	DeltaSeconds -= Wait;
	if (StartRemaining > 0.0f)
	{
		return false;
	}

	if (Position < EndPosition)
	{
		TimeAtEnd = 0.0f;
		const float UnitsPerSecond = FMath::Max(1.0f, Speed);
		const float TravelSeconds = (EndPosition - Position) / UnitsPerSecond;
		if (DeltaSeconds < TravelSeconds)
		{
			Position += DeltaSeconds * UnitsPerSecond;
			return false;
		}
		DeltaSeconds -= TravelSeconds;
	}

	Position = EndPosition;
	TimeAtEnd += DeltaSeconds;
	return TimeAtEnd >= EndHoldSeconds;
}

UArenaCreditsWidget::UArenaCreditsWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputConfig = EArenaWidgetInputMode::Menu;
	bIsBackHandler = true;
	bIsBackActionDisplayedInActionBar = true;
	SetIsFocusable(true);
}

void UArenaCreditsWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	PlaybackHandle = RegisterUIActionBinding(FBindUIActionArgs(PlaybackAction, true,
		FSimpleDelegate::CreateUObject(this, &ThisClass::TogglePlayback)));

	auto BindDirection = [this](const FDataTableRowHandle& Action, float Direction)
	{
		FBindUIActionArgs Args(Action, true, FSimpleDelegate::CreateUObject(this, &ThisClass::Browse, Direction));
		RegisterUIActionBinding(Args);
		Args.KeyEvent = IE_Repeat;
		Args.bDisplayInActionBar = false;
		RegisterUIActionBinding(Args);
	};
	BindDirection(UpAction, -1.0f);
	BindDirection(DownAction, 1.0f);
}

void UArenaCreditsWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	Playback.Start(StartHoldSeconds);
	RefreshPlaybackAction();
	PopulateCredits();
	BP_OnPositionChanged(Playback.Position);
}

UWidget* UArenaCreditsWidget::NativeGetDesiredFocusTarget() const
{
	return const_cast<UArenaCreditsWidget*>(this);
}

void UArenaCreditsWidget::PopulateCredits()
{
	BP_ResetCredits();
	TArray<FArenaCreditRow*> Rows;
	if (CreditsTable && CreditsTable->GetRowStruct() == FArenaCreditRow::StaticStruct())
	{
		CreditsTable->GetAllRows(TEXT("Credits"), Rows);
	}

	Rows.StableSort([](const FArenaCreditRow& Left, const FArenaCreditRow& Right)
	{
		return Left.SortOrder < Right.SortOrder;
	});

	bool bHasContent = false;
	for (const FArenaCreditRow* Row : Rows)
	{
		if (!Row->Section.IsEmptyOrWhitespace() || !Row->Role.IsEmptyOrWhitespace()
			|| !Row->Attribution.IsEmptyOrWhitespace() || !Row->Details.IsEmptyOrWhitespace())
		{
			BP_AddCredit(Row->Section, Row->Role, Row->Attribution, Row->Details);
			bHasContent = true;
		}
	}

	if (!bHasContent)
	{
		BP_AddCredit(FText::GetEmpty(), FText::GetEmpty(), FText::GetEmpty(), LOCTEXT("Empty", "No credits available."));
	}
}

void UArenaCreditsWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);

	if (!IsActivated() || Playback.bPaused || CreditsScroll->GetCachedGeometry().GetLocalSize().Y <= 0.0f)
	{
		return;
	}

	const float PreviousPosition = Playback.Position;
	const bool bFinished = Playback.Advance(InDeltaTime, CreditsScroll->GetScrollOffsetOfEnd(), ScrollSpeed, EndHoldSeconds);
	if (Playback.Position != PreviousPosition)
	{
		BP_OnPositionChanged(Playback.Position);
	}
	if (bFinished)
	{
		DeactivateWidget();
	}
}

FReply UArenaCreditsWidget::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (IsActivated() && InMouseEvent.GetWheelDelta() != 0.0f)
	{
		Browse(-InMouseEvent.GetWheelDelta());
		return FReply::Handled();
	}
	return Super::NativeOnMouseWheel(InGeometry, InMouseEvent);
}

void UArenaCreditsWidget::TogglePlayback()
{
	if (IsActivated())
	{
		Playback.bPaused = !Playback.bPaused;
		RefreshPlaybackAction();
	}
}

void UArenaCreditsWidget::Browse(float Direction)
{
	if (IsActivated())
	{
		Playback.Browse(Direction * BrowseStep, CreditsScroll->GetScrollOffsetOfEnd());
		BP_OnPositionChanged(Playback.Position);
		RefreshPlaybackAction();
	}
}

void UArenaCreditsWidget::RefreshPlaybackAction()
{
	PlaybackHandle.SetDisplayName(Playback.bPaused ? LOCTEXT("Resume", "RESUME") : LOCTEXT("Pause", "PAUSE"));
}

#undef LOCTEXT_NAMESPACE
