// Copyright Ludens Studio. All Rights Reserved.

#include "UI/Widget/ArenaPreparationWidget.h"

#include "Engine/World.h"
#include "GameState/ArenaGameState.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaPreparationWidget)

void UArenaPreparationWidget::NativeConstruct()
{
	Super::NativeConstruct();

	LastSeconds = INDEX_NONE;
	RefreshCountdown();
}

void UArenaPreparationWidget::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
	Super::NativeTick(Geometry, DeltaTime);

	// This cue exists only during preparation. Read the same frame's server time as the top bar.
	RefreshCountdown();
}

void UArenaPreparationWidget::RefreshCountdown()
{
	const UWorld* World = GetWorld();
	const AArenaGameState* Game = World ? World->GetGameState<AArenaGameState>() : nullptr;
	const int32 Seconds = Game ? Game->GetPreparationSecondsRemaining() : 0;
	if (LastSeconds != Seconds)
	{
		LastSeconds = Seconds;
		OnPreparationSecondChanged(Seconds);
	}
}
