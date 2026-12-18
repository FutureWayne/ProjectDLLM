// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "GameSettingValue.h"
#include "UserSettings/EnhancedInputUserSettings.h"

#include "ArenaSettingKeyboardInput.generated.h"

UCLASS()
class ARENA_API UArenaSettingKeyboardInput : public UGameSettingValue
{
	GENERATED_BODY()

public:
	UArenaSettingKeyboardInput();

	bool InitializeInputData(const UEnhancedPlayerMappableKeyProfile& Profile, const FKeyMappingRow& Row);
	virtual void StoreInitial() override;
	virtual bool HasChangedFromInitial() const override;
	virtual void ResetToDefault() override;
	virtual void RestoreToInitial() override;

	FKey GetKey(int32 Index) const;
	FText GetKeyText(int32 Index) const;
	bool ChangeBinding(int32 Index, FKey NewKey);
	TArray<FText> GetConflictingActions(FKey Key) const;
	bool IsMappingCustomized() const;

private:
	struct FBinding
	{
		EPlayerMappableKeySlot Slot = EPlayerMappableKeySlot::Unspecified;
		FName DeviceId;
		FKey InitialKey;
	};

	UEnhancedInputUserSettings* GetUserSettings() const;
	const FPlayerKeyMapping* FindMapping(int32 Index) const;
	bool SetKey(int32 Index, FKey Key);

	FString ProfileId;
	FName ActionMappingName;
	TArray<FBinding> Bindings;
};
