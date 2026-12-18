// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "AudioMixerBlueprintLibrary.h"
#include "GameSettingValueDiscreteDynamic.h"

#include "ArenaSettingValueDiscreteDynamic_AudioOutputDevice.generated.h"

enum class EAudioDeviceChangedRole : uint8;

UCLASS()
class UArenaSettingValueDiscreteDynamic_AudioOutputDevice : public UGameSettingValueDiscreteDynamic
{
	GENERATED_BODY()

protected:
	virtual void OnInitialized() override;
	virtual void OnGatherEditState(FGameSettingEditableState& InOutEditState) const override;

private:
	void RefreshDevices();
	void HandleDeviceListChanged(FString DeviceId);
	void HandleDefaultDeviceChanged(EAudioDeviceChangedRole Role, FString DeviceId);
	void HandleDeviceSwap(const FString& DeviceId);

	UFUNCTION()
	void OnAudioOutputDevicesObtained(const TArray<FAudioOutputDeviceInfo>& AvailableDevices);
};
