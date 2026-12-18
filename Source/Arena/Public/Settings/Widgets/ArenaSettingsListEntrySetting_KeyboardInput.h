// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Widgets/GameSettingListEntry.h"

#include "ArenaSettingsListEntrySetting_KeyboardInput.generated.h"

class UKeyAlreadyBoundWarning;

class UGameSetting;
class UGameSettingPressAnyKey;
class UArenaButtonBase;
class UArenaSettingKeyboardInput;
class UObject;

//////////////////////////////////////////////////////////////////////////
// UArenaSettingsListEntrySetting_KeyboardInput
//////////////////////////////////////////////////////////////////////////

UCLASS(Abstract, Blueprintable, meta = (Category = "Settings", DisableNativeTick))
class UArenaSettingsListEntrySetting_KeyboardInput : public UGameSettingListEntry_Setting
{
	GENERATED_BODY()

public:
	virtual void SetSetting(UGameSetting* InSetting) override;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeOnEntryReleased() override;
	virtual void OnSettingChanged() override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Settings")
	void OnBindingUpdated(bool bCustomized);

private:
	void CaptureKey(int32 Index);
	void HandleKeySelected(FKey Key, int32 Index, FKey ExpectedKey);
	void ReleaseCapture();
	void HandleClearClicked();
	void HandleResetToDefaultClicked();
	void Refresh();

	TWeakObjectPtr<UGameSettingPressAnyKey> ActiveCapture;

	UPROPERTY(Transient)
	TObjectPtr<UArenaSettingKeyboardInput> KeyboardInputSetting;

	UPROPERTY(EditDefaultsOnly)
	TSubclassOf<UGameSettingPressAnyKey> PressAnyKeyPanelClass;

	UPROPERTY(EditDefaultsOnly)
	TSubclassOf<UKeyAlreadyBoundWarning> KeyAlreadyBoundWarningPanelClass;

private:	// Bound Widgets
	UPROPERTY(BlueprintReadOnly, meta = (BindWidget, BlueprintProtected = true, AllowPrivateAccess = true))
	TObjectPtr<UArenaButtonBase> Button_PrimaryKey;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget, BlueprintProtected = true, AllowPrivateAccess = true))
	TObjectPtr<UArenaButtonBase> Button_SecondaryKey;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget, BlueprintProtected = true, AllowPrivateAccess = true))
	TObjectPtr<UArenaButtonBase> Button_Clear;

	UPROPERTY(BlueprintReadOnly, meta = (BindWidget, BlueprintProtected = true, AllowPrivateAccess = true))
	TObjectPtr<UArenaButtonBase> Button_ResetToDefault;
};
