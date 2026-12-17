// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "GameSettingValueDiscrete.h"
#include "Scalability.h"

#include "ArenaSettingValueDiscrete_OverallQuality.generated.h"

class UObject;

UCLASS()
class UArenaSettingValueDiscrete_OverallQuality : public UGameSettingValueDiscrete
{
	GENERATED_BODY()
	
public:

	UArenaSettingValueDiscrete_OverallQuality();

	void RecommendQuality(UGameSetting* Action, ULocalPlayer* Player);

	/** UGameSettingValue */
	virtual void StoreInitial() override;
	virtual bool HasChangedFromInitial() const override;
	virtual void ResetToDefault() override;
	virtual void RestoreToInitial() override;

	/** UGameSettingValueDiscrete */
	virtual void SetDiscreteOptionByIndex(int32 Index) override;
	virtual int32 GetDiscreteOptionIndex() const override;
	virtual int32 GetDiscreteOptionDefaultIndex() const override;
	virtual TArray<FText> GetDiscreteOptions() const override;

protected:
	/** UGameSettingValue */
	virtual void OnInitialized() override;
	virtual void OnSettingChanged(EGameSettingChangeReason Reason) override;
	
	int32 GetCustomOptionIndex() const;
	int32 GetOverallQualityLevel() const;

	Scalability::FQualityLevels InitialQuality{false};
	TArray<FText> Options;
	TArray<FText> OptionsWithCustom;

};
