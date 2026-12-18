// Copyright Epic Games, Inc. All Rights Reserved.

#include "Settings/CustomSettings/ArenaSettingValueDiscreteDynamic_AudioOutputDevice.h"

#include "AudioDeviceNotificationSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Settings/ArenaSettingsLocal.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaSettingValueDiscreteDynamic_AudioOutputDevice)

#define LOCTEXT_NAMESPACE "ArenaSettings"

void UArenaSettingValueDiscreteDynamic_AudioOutputDevice::OnInitialized()
{
	SetDefaultValueFromString(TEXT(""));
	AddDynamicOption(TEXT(""), LOCTEXT("DefaultAudioDevice", "System Default"));
	Super::OnInitialized();

	UArenaSettingsLocal::Get()->OnAudioOutputDeviceChanged.AddUObject(this, &ThisClass::HandleDeviceSwap);
	if (UAudioDeviceNotificationSubsystem* Devices = UAudioDeviceNotificationSubsystem::Get())
	{
		Devices->DeviceAddedNative.AddUObject(this, &ThisClass::HandleDeviceListChanged);
		Devices->DeviceRemovedNative.AddUObject(this, &ThisClass::HandleDeviceListChanged);
		Devices->DefaultRenderDeviceChangedNative.AddUObject(this, &ThisClass::HandleDefaultDeviceChanged);
	}

	RefreshDevices();
}

void UArenaSettingValueDiscreteDynamic_AudioOutputDevice::OnGatherEditState(FGameSettingEditableState& InOutEditState) const
{
	Super::OnGatherEditState(InOutEditState);
	if (UArenaSettingsLocal::Get()->IsChangingAudioOutput())
	{
		InOutEditState.Disable(LOCTEXT("ChangingAudioOutput", "Switching audio output…"));
	}
	else if (OptionValues.Num() < 2)
	{
		InOutEditState.Disable(LOCTEXT("NoAudioDevices", "No selectable audio outputs are available."));
	}
}

void UArenaSettingValueDiscreteDynamic_AudioOutputDevice::RefreshDevices()
{
	if (LocalPlayer && GEngine && GEngine->UseSound())
	{
		FOnAudioOutputDevicesObtained Callback;
		Callback.BindDynamic(this, &ThisClass::OnAudioOutputDevicesObtained);
		UAudioMixerBlueprintLibrary::GetAvailableAudioOutputDevices(LocalPlayer, Callback);
	}
}

void UArenaSettingValueDiscreteDynamic_AudioOutputDevice::OnAudioOutputDevicesObtained(const TArray<FAudioOutputDeviceInfo>& AvailableDevices)
{
	OptionValues.Reset(AvailableDevices.Num() + 1);
	OptionDisplayTexts.Reset(AvailableDevices.Num() + 1);
	AddDynamicOption(TEXT(""), LOCTEXT("DefaultAudioDevice", "System Default"));
	for (const FAudioOutputDeviceInfo& Device : AvailableDevices)
	{
		if (!Device.DeviceId.IsEmpty() && !Device.Name.IsEmpty() && !HasDynamicOption(Device.DeviceId))
		{
			AddDynamicOption(Device.DeviceId, FText::FromString(Device.Name));
		}
	}

	// A disconnected output can disappear while a draft selection is still open.
	if (!HasDynamicOption(GetValueAsString()))
	{
		AddDynamicOption(GetValueAsString(), LOCTEXT("DisconnectedAudioDevice", "Disconnected"));
	}
	RefreshEditableState();
}

void UArenaSettingValueDiscreteDynamic_AudioOutputDevice::HandleDeviceListChanged(FString DeviceId)
{
	RefreshDevices();
}

void UArenaSettingValueDiscreteDynamic_AudioOutputDevice::HandleDefaultDeviceChanged(EAudioDeviceChangedRole Role, FString DeviceId)
{
	RefreshDevices();
}

void UArenaSettingValueDiscreteDynamic_AudioOutputDevice::HandleDeviceSwap(const FString& DeviceId)
{
	const UArenaSettingsLocal* Settings = UArenaSettingsLocal::Get();
	if (!Settings->IsChangingAudioOutput())
	{
		// The mixer has confirmed the device or reverted to the last working output.
		StoreInitial();
		RefreshDevices();
	}

	SetWarningRichText(Settings->DidAudioOutputChangeFail()
		? LOCTEXT("DeviceSwapFailed", "The selected output is unavailable. The previous output was restored.")
		: FText::GetEmpty());
	RefreshEditableState();
}

#undef LOCTEXT_NAMESPACE
