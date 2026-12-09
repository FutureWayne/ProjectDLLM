// Copyright Ludens Studio. All Rights Reserved.


#include "UI/ArenaButtonBase.h"

#include "CommonActionWidget.h"
#include "CommonInputSubsystem.h"
#include "CommonInputTypeEnum.h"
#include "Engine/LocalPlayer.h"

void UArenaButtonBase::NativePreConstruct()
{
	Super::NativePreConstruct();

	RefreshInputActionVisibility();
	UpdateButtonStyle();
	RefreshButtonText();
}

void UArenaButtonBase::UpdateInputActionWidget()
{
	Super::UpdateInputActionWidget();

	RefreshInputActionVisibility();
	UpdateButtonStyle();
	RefreshButtonText();
}

void UArenaButtonBase::SetButtonText(const FText& InText)
{
	bOverride_ButtonText = InText.IsEmpty();
	ButtonText = InText;
	RefreshButtonText();
}

void UArenaButtonBase::RefreshButtonText()
{
	if (bOverride_ButtonText || ButtonText.IsEmpty())
	{
		if (InputActionWidget)
		{
			const FText ActionDisplayText = InputActionWidget->GetDisplayText();	
			if (!ActionDisplayText.IsEmpty())
			{
				UpdateButtonText(ActionDisplayText);
				return;
			}
		}
	}
	
	UpdateButtonText(ButtonText);	
}

void UArenaButtonBase::RefreshInputActionVisibility(ECommonInputType CurrentInputType)
{
	if (!InputActionWidget)
	{
		return;
	}

	// Hide leading keycap prompts on PC (mouse & keyboard); show them only when navigating with a gamepad.
	const bool bShouldHideActionPrompt = (CurrentInputType != ECommonInputType::Gamepad);
	InputActionWidget->SetHidden(bShouldHideActionPrompt);
}

void UArenaButtonBase::RefreshInputActionVisibility()
{
	const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	const UCommonInputSubsystem* InputSubsystem = LocalPlayer ? UCommonInputSubsystem::Get(LocalPlayer) : nullptr;
	const ECommonInputType CurrentInputType = InputSubsystem
		? InputSubsystem->GetCurrentInputType()
		: ECommonInputType::MouseAndKeyboard;
	RefreshInputActionVisibility(CurrentInputType);
}

void UArenaButtonBase::OnInputMethodChanged(ECommonInputType CurrentInputType)
{
	Super::OnInputMethodChanged(CurrentInputType);

	RefreshInputActionVisibility(CurrentInputType);
	UpdateButtonStyle();
}
