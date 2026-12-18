// Copyright Ludens Studio. All Rights Reserved.

#include "Settings/Widgets/ArenaSettingsListEntrySetting_KeyboardInput.h"

#include "CommonUIExtensions.h"
#include "NativeGameplayTags.h"
#include "Settings/CustomSettings/ArenaSettingKeyboardInput.h"
#include "UI/ArenaButtonBase.h"
#include "Widgets/Misc/GameSettingPressAnyKey.h"
#include "Widgets/Misc/KeyAlreadyBoundWarning.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaSettingsListEntrySetting_KeyboardInput)

#define LOCTEXT_NAMESPACE "ArenaSettings"

UE_DEFINE_GAMEPLAY_TAG_STATIC(PressAnyKeyLayer, "UI.Layer.Modal");

void UArenaSettingsListEntrySetting_KeyboardInput::SetSetting(UGameSetting* InSetting)
{
	ReleaseCapture();
	KeyboardInputSetting = CastChecked<UArenaSettingKeyboardInput>(InSetting);

	Super::SetSetting(InSetting);

	Refresh();
}

void UArenaSettingsListEntrySetting_KeyboardInput::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	
	Button_PrimaryKey->OnClicked().AddUObject(this, &ThisClass::CaptureKey, 0);
	Button_SecondaryKey->OnClicked().AddUObject(this, &ThisClass::CaptureKey, 1);
	Button_Clear->OnClicked().AddUObject(this, &ThisClass::HandleClearClicked);
	Button_ResetToDefault->OnClicked().AddUObject(this, &ThisClass::HandleResetToDefaultClicked);
}

void UArenaSettingsListEntrySetting_KeyboardInput::CaptureKey(int32 Index)
{
	if (!KeyboardInputSetting || (ActiveCapture.IsValid() && ActiveCapture->IsActivated()))
	{
		return;
	}
	ReleaseCapture();

	if (UGameSettingPressAnyKey* Panel = Cast<UGameSettingPressAnyKey>(
		UCommonUIExtensions::PushContentToLayer_ForPlayer(GetOwningLocalPlayer(), PressAnyKeyLayer, PressAnyKeyPanelClass)))
	{
		ActiveCapture = Panel;
		Panel->OnKeySelected.AddUObject(this, &ThisClass::HandleKeySelected, Index, EKeys::Invalid);
		Panel->OnKeySelectionCanceled.AddUObject(this, &ThisClass::ReleaseCapture);
	}
}

void UArenaSettingsListEntrySetting_KeyboardInput::HandleKeySelected(FKey Key, int32 Index, FKey ExpectedKey)
{
	ReleaseCapture();
	if (!KeyboardInputSetting || KeyboardInputSetting->GetKey(Index) == Key)
	{
		return;
	}

	if (ExpectedKey.IsValid())
	{
		if (Key == ExpectedKey)
		{
			KeyboardInputSetting->ChangeBinding(Index, Key);
		}
		return;
	}

	const TArray<FText> Conflicts = KeyboardInputSetting->GetConflictingActions(Key);
	if (Conflicts.IsEmpty())
	{
		KeyboardInputSetting->ChangeBinding(Index, Key);
		return;
	}

	if (UKeyAlreadyBoundWarning* Warning = Cast<UKeyAlreadyBoundWarning>(
		UCommonUIExtensions::PushContentToLayer_ForPlayer(GetOwningLocalPlayer(), PressAnyKeyLayer, KeyAlreadyBoundWarningPanelClass)))
	{
		ActiveCapture = Warning;
		Warning->SetWarningText(FText::Format(LOCTEXT("SharedKey", "{0} is already bound to {1}."), Key.GetDisplayName(), FText::Join(LOCTEXT("ActionSeparator", ", "), Conflicts)));
		Warning->SetCancelText(FText::Format(LOCTEXT("ConfirmSharedKey", "Press {0} again to share the key with {1}. Any other key cancels."), Key.GetDisplayName(), KeyboardInputSetting->GetDisplayName()));
		Warning->OnKeySelected.AddUObject(this, &ThisClass::HandleKeySelected, Index, Key);
		Warning->OnKeySelectionCanceled.AddUObject(this, &ThisClass::ReleaseCapture);
	}
}

void UArenaSettingsListEntrySetting_KeyboardInput::ReleaseCapture()
{
	if (UGameSettingPressAnyKey* Panel = ActiveCapture.Get())
	{
		Panel->OnKeySelected.RemoveAll(this);
		Panel->OnKeySelectionCanceled.RemoveAll(this);
	}
	ActiveCapture.Reset();
}

void UArenaSettingsListEntrySetting_KeyboardInput::HandleClearClicked()
{
	KeyboardInputSetting->ChangeBinding(0, EKeys::Invalid);
	KeyboardInputSetting->ChangeBinding(1, EKeys::Invalid);
}

void UArenaSettingsListEntrySetting_KeyboardInput::HandleResetToDefaultClicked()
{
	KeyboardInputSetting->ResetToDefault();
}

void UArenaSettingsListEntrySetting_KeyboardInput::OnSettingChanged()
{
	Refresh();
}

void UArenaSettingsListEntrySetting_KeyboardInput::Refresh()
{
	if (KeyboardInputSetting)
	{
		Button_PrimaryKey->SetButtonText(KeyboardInputSetting->GetKeyText(0));
		Button_SecondaryKey->SetButtonText(KeyboardInputSetting->GetKeyText(1));
		OnBindingUpdated(KeyboardInputSetting->IsMappingCustomized());
	}
}

void UArenaSettingsListEntrySetting_KeyboardInput::NativeOnEntryReleased()
{
	ReleaseCapture();
	Super::NativeOnEntryReleased();

	KeyboardInputSetting = nullptr;
}

#undef LOCTEXT_NAMESPACE
