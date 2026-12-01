// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaMenuNavButton.h"

void UArenaMenuNavButton::SetNavMetadata(const FText& InIndexLabel, const FText& InTitleText, const FText& InSubtitleText, bool bInIsDestructive)
{
	IndexLabel = InIndexLabel;
	SubtitleText = InSubtitleText;
	bIsDestructive = bInIsDestructive;

	SetButtonText(InTitleText);
	BP_OnNavMetadataUpdated(IndexLabel, SubtitleText, bIsDestructive);
}

void UArenaMenuNavButton::SetBusy(bool bInBusy, const FText& InBusyText)
{
	bIsBusy = bInBusy;
	BusyText = InBusyText;

	SetIsInteractionEnabled(!bIsBusy);
	BP_OnBusyStateChanged(bIsBusy, BusyText);
}

void UArenaMenuNavButton::NativePreConstruct()
{
	Super::NativePreConstruct();

	// Emit the current state so the designer preview and the runtime widget start from the same snapshot.
	BP_OnNavMetadataUpdated(IndexLabel, SubtitleText, bIsDestructive);
	BP_OnBusyStateChanged(bIsBusy, BusyText);
}

void UArenaMenuNavButton::NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnAddedToFocusPath(InFocusEvent);

	bHasFocusPath = true;
	BP_OnFocusPathChanged(true);
}

void UArenaMenuNavButton::NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnRemovedFromFocusPath(InFocusEvent);

	bHasFocusPath = false;
	BP_OnFocusPathChanged(false);
}
