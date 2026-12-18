// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaSettingScreen.h"

#include "GameSettingValueDiscrete.h"
#include "GameSettingValueScalar.h"
#include "Input/CommonUIInputTypes.h"
#include "Messaging/CommonGameDialog.h"
#include "Messaging/CommonMessagingSubsystem.h"
#include "Player/ArenaLocalPlayer.h"
#include "Settings/ArenaGameSettingRegistry.h"
#include "Settings/CustomSettings/ArenaSettingAction_SafeZoneEditor.h"
#include "Settings/CustomSettings/ArenaSettingKeyboardInput.h"
#include "UI/ArenaTabListWidgetBase.h"
#include "Widgets/GameSettingPanel.h"

#define LOCTEXT_NAMESPACE "ArenaSettings"

void UArenaSettingScreen::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	BackHandle = RegisterUIActionBinding(FBindUIActionArgs(BackInputActionData, true, FSimpleDelegate::CreateUObject(this, &ThisClass::HandleBackAction)));
	ResetHandle = RegisterUIActionBinding(FBindUIActionArgs(ResetInputActionData, true, FSimpleDelegate::CreateUObject(this, &ThisClass::HandleResetAction)));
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
	if (HaveSettingsBeenChanged())
	{
		CancelChanges();
	}
	ChangeTracker.StopWatchingRegistry();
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
	UArenaGameSettingRegistry* NewRegistry = NewObject<UArenaGameSettingRegistry>(this);
	
	if (UArenaLocalPlayer* LocalPlayer = CastChecked<UArenaLocalPlayer>(GetOwningLocalPlayer()))
	{
		NewRegistry->Initialize(LocalPlayer);
	}
	
	return NewRegistry;
}

bool UArenaSettingScreen::CanHandleSettingsAction() const
{
	return IsActivated() && !bIsClosing && !bAwaitingDiscardDecision;
}

void UArenaSettingScreen::HandleBackAction()
{
	if (!CanHandleSettingsAction())
	{
		return;
	}

	if (AttemptToPopNavigation())
	{
		return;
	}

	if (!HaveSettingsBeenChanged())
	{
		BeginCloseRequest();
		return;
	}

	bAwaitingDiscardDecision = true;
	const FCommonMessagingResultDelegate OnDecision = FCommonMessagingResultDelegate::CreateWeakLambda(this, [this](ECommonMessagingResult Result)
	{
		if (!bAwaitingDiscardDecision || !IsActivated())
		{
			return;
		}

		bAwaitingDiscardDecision = false;
		if (Result == ECommonMessagingResult::Confirmed)
		{
			CancelChanges();
			BeginCloseRequest();
		}
		else if (Result == ECommonMessagingResult::Unknown)
		{
			// No modal layer or dialog service. Roll back and leave synchronously.
			CancelChanges();
			DeactivateWidget();
		}
	});

	UCommonMessagingSubsystem* Messaging = ULocalPlayer::GetSubsystem<UCommonMessagingSubsystem>(GetOwningLocalPlayer());
	if (!Messaging)
	{
		OnDecision.ExecuteIfBound(ECommonMessagingResult::Unknown);
		return;
	}

	UCommonGameDialogDescriptor* Dialog = UCommonGameDialogDescriptor::CreateConfirmationYesNo(
		LOCTEXT("DiscardTitle", "UNSAVED CHANGES"),
		LOCTEXT("DiscardBody", "Discard your changes across all tabs and leave settings?"));
	for (FConfirmationDialogAction& Action : Dialog->ButtonActions)
	{
		Action.OptionalDisplayText = Action.Result == ECommonMessagingResult::Confirmed
			? LOCTEXT("Discard", "DISCARD")
			: LOCTEXT("KeepEditing", "KEEP EDITING");
	}

	Messaging->ShowConfirmation(Dialog, OnDecision);
}

void UArenaSettingScreen::HandleResetAction()
{
	if (!CanHandleSettingsAction())
	{
		return;
	}

	// Snapshot eligibility first. Resetting a parent option can disable a sibling, such as color correction strength.
	const TArray<UGameSetting*> ToReset = GetSettingsPanel()->GetVisibleSettings().FilterByPredicate([](const UGameSetting* Setting)
	{
		const FGameSettingEditableState& State = Setting->GetEditState();
		return State.IsEnabled() && State.IsResetable();
	});

	for (UGameSetting* Setting : ToReset)
	{
		if (UArenaSettingAction_SafeZoneEditor* SafeZone = Cast<UArenaSettingAction_SafeZoneEditor>(Setting))
		{
			SafeZone->ResetSafeZone();
		}
		else if (UGameSettingValueScalar* Scalar = Cast<UGameSettingValueScalar>(Setting))
		{
			const TOptional<double> Default = Scalar->GetDefaultValue();
			if (Default.IsSet() && !FMath::IsNearlyEqual(Default.GetValue(), Scalar->GetValue(), UE_KINDA_SMALL_NUMBER))
			{
				Scalar->ResetToDefault();
			}
		}
		else if (UGameSettingValueDiscrete* Option = Cast<UGameSettingValueDiscrete>(Setting))
		{
			const int32 DefaultIndex = Option->GetDiscreteOptionDefaultIndex();
			if (DefaultIndex != INDEX_NONE && Option->GetDiscreteOptionIndex() != DefaultIndex)
			{
				Option->ResetToDefault();
			}
		}
		else if (UArenaSettingKeyboardInput* Binding = Cast<UArenaSettingKeyboardInput>(Setting))
		{
			if (Binding->IsMappingCustomized())
			{
				Binding->ResetToDefault();
			}
		}
	}
}

void UArenaSettingScreen::HandleApplyAction()
{
	if (!CanHandleSettingsAction())
	{
		return;
	}

	ApplyChanges();
}

void UArenaSettingScreen::HandleCancelChangesAction()
{
	if (!CanHandleSettingsAction())
	{
		return;
	}

	CancelChanges();
}

void UArenaSettingScreen::OnSettingsDirtyStateChanged_Implementation(bool bSettingsDirty)
{
	OnPendingChangesChanged(bSettingsDirty);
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

void UArenaSettingScreen::BeginCloseRequest()
{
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

bool UArenaSettingScreen::BP_OnCloseRequested_Implementation()
{
	return false;
}

void UArenaSettingScreen::CompleteCloseRequest()
{
	if (bIsClosing && IsActivated())
	{
		DeactivateWidget();
	}
}

void UArenaSettingScreen::ResetClosingState()
{
	bAwaitingDiscardDecision = false;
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

#undef LOCTEXT_NAMESPACE
