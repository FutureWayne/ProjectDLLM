// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaMenuNavButton.h"

#include "CommonInputSubsystem.h"
#include "CommonInputTypeEnum.h"
#include "Engine/LocalPlayer.h"
#include "Input/Events.h"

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

	// Mouse clicks must not leave a button stuck in the focused state once the cursor moves away.
	// Show persistent focus only for directional/tab navigation or while using a gamepad.
	const EFocusCause FocusCause = InFocusEvent.GetCause();
	const bool bShouldShowFocus = (FocusCause == EFocusCause::Navigation)
		|| (FocusCause != EFocusCause::Mouse && IsUsingGamepad());
	SetFocusPathVisualState(bShouldShowFocus);
}

void UArenaMenuNavButton::NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnRemovedFromFocusPath(InFocusEvent);

	SetFocusPathVisualState(false);
}

void UArenaMenuNavButton::NativeOnHovered()
{
	Super::NativeOnHovered();

	// In pointer mode, moving focus to the hovered button clears any stale keyboard focus on another button
	// without locking this button into persistent focus (NativeOnAddedToFocusPath ignores non-navigation focus).
	if (IsFocusable() && !IsUsingGamepad() && !HasAnyUserFocus())
	{
		SetFocus();
	}
}

void UArenaMenuNavButton::NativeOnUnhovered()
{
	Super::NativeOnUnhovered();

	if (!IsUsingGamepad())
	{
		SetFocusPathVisualState(false);
	}
}

void UArenaMenuNavButton::OnInputMethodChanged(ECommonInputType CurrentInputType)
{
	Super::OnInputMethodChanged(CurrentInputType);

	if (CurrentInputType == ECommonInputType::Gamepad)
	{
		SetFocusPathVisualState(HasAnyUserFocus());
	}
	else if (CurrentInputType == ECommonInputType::MouseAndKeyboard)
	{
		SetFocusPathVisualState(false);
	}
}

bool UArenaMenuNavButton::IsUsingGamepad() const
{
	const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	const UCommonInputSubsystem* InputSubsystem = LocalPlayer ? UCommonInputSubsystem::Get(LocalPlayer) : nullptr;
	return InputSubsystem && InputSubsystem->GetCurrentInputType() == ECommonInputType::Gamepad;
}

void UArenaMenuNavButton::SetFocusPathVisualState(bool bInHasFocusPath)
{
	if (bHasFocusPath == bInHasFocusPath)
	{
		return;
	}

	bHasFocusPath = bInHasFocusPath;
	BP_OnFocusPathChanged(bHasFocusPath);
}
