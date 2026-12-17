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

void UArenaSettingScreen::NativeDestruct()
{
	if (HaveSettingsBeenChanged())
	{
		CancelChanges();
	}
	ChangeTracker.StopWatchingRegistry();
	Super::NativeDestruct();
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

void UArenaSettingScreen::HandleBackAction()
{
	if (AttemptToPopNavigation())
	{
		return;
	}

	if (!HaveSettingsBeenChanged())
	{
		DeactivateWidget();
		return;
	}

	const FCommonMessagingResultDelegate OnDecision = FCommonMessagingResultDelegate::CreateWeakLambda(this, [this](ECommonMessagingResult Result)
	{
		// Unknown means the dialog could not be presented. Never commit an unconfirmed draft.
		if (IsActivated() && (Result == ECommonMessagingResult::Confirmed || Result == ECommonMessagingResult::Unknown))
		{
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
	ApplyChanges();
}

void UArenaSettingScreen::HandleCancelChangesAction()
{
	CancelChanges();
}

void UArenaSettingScreen::OnSettingsDirtyStateChanged_Implementation(bool bSettingsDirty)
{
	OnPendingChangesChanged(bSettingsDirty);
	if (bSettingsDirty)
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

#undef LOCTEXT_NAMESPACE
