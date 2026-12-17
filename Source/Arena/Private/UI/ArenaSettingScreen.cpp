// Copyright Ludens Studio. All Rights Reserved.


#include "UI/ArenaSettingScreen.h"

#include "Input/CommonUIInputTypes.h"
#include "Player/ArenaLocalPlayer.h"
#include "Settings/ArenaGameSettingRegistry.h"
#include "UI/ArenaTabListWidgetBase.h"


class UGameSettingRegistry;

void UArenaSettingScreen::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	BackHandle = RegisterUIActionBinding(FBindUIActionArgs(BackInputActionData, true, FSimpleDelegate::CreateUObject(this, &ThisClass::HandleBackAction)));
	ApplyHandle = RegisterUIActionBinding(FBindUIActionArgs(ApplyInputActionData, true, FSimpleDelegate::CreateUObject(this, &ThisClass::HandleApplyAction)));
	CancelChangesHandle = RegisterUIActionBinding(FBindUIActionArgs(CancelChangesInputActionData, true, FSimpleDelegate::CreateUObject(this, &ThisClass::HandleCancelChangesAction)));
}

void UArenaSettingScreen::NativeOnActivated()
{
	ResetClosingState();

	Super::NativeOnActivated();
}

void UArenaSettingScreen::NativeOnDeactivated()
{
	ResetClosingState();

	Super::NativeOnDeactivated();
}

void UArenaSettingScreen::NativeDestruct()
{
	ResetClosingState();

	Super::NativeDestruct();
}

FReply UArenaSettingScreen::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (bIsClosing)
	{
		return FReply::Handled();
	}

	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

UGameSettingRegistry* UArenaSettingScreen::CreateRegistry()
{
	UArenaGameSettingRegistry* NewRegistry = NewObject<UArenaGameSettingRegistry>();
	
	if (UArenaLocalPlayer* LocalPlayer = CastChecked<UArenaLocalPlayer>(GetOwningLocalPlayer()))
	{
		NewRegistry->Initialize(LocalPlayer);
	}
	
	return NewRegistry;
}

void UArenaSettingScreen::HandleBackAction()
{
	if (bIsClosing || !IsActivated())
	{
		return;
	}

	if (AttemptToPopNavigation())
	{
		return;
	}

	ApplyChanges();

	bIsClosing = true;
	if (TopSettingsTabs)
	{
		TopSettingsTabs->SetListeningForInput(false);
		bPausedTabListInput = true;
	}

	if (!BP_OnCloseRequested())
	{
		CompleteCloseRequest();
	}
}

void UArenaSettingScreen::HandleApplyAction()
{
	if (bIsClosing || !IsActivated())
	{
		return;
	}

	ApplyChanges();
}

void UArenaSettingScreen::HandleCancelChangesAction()
{
	if (bIsClosing || !IsActivated())
	{
		return;
	}

	CancelChanges();
}

bool UArenaSettingScreen::BP_OnCloseRequested_Implementation()
{
	return false;
}

void UArenaSettingScreen::CompleteCloseRequest()
{
	if (!bIsClosing || !IsActivated())
	{
		return;
	}

	ResetClosingState();
	DeactivateWidget();
}

void UArenaSettingScreen::OnSettingsDirtyStateChanged_Implementation(bool bSettingsDirty)
{
	if (bSettingsDirty && !bIsClosing)
	{
		if (!GetActionBindings().Contains(ApplyHandle))
		{
			AddActionBinding(ApplyHandle);
		}
		if (!GetActionBindings().Contains(CancelChangesHandle))
		{
			AddActionBinding(CancelChangesHandle);
		}
	}
	else
	{
		RemoveActionBinding(ApplyHandle);
		RemoveActionBinding(CancelChangesHandle);
	}
}

void UArenaSettingScreen::ResetClosingState()
{
	bIsClosing = false;

	if (bPausedTabListInput)
	{
		bPausedTabListInput = false;
		if (TopSettingsTabs && IsConstructed())
		{
			TopSettingsTabs->SetListeningForInput(true);
		}
	}
}
