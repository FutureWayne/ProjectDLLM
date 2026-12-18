// Copyright Epic Games, Inc. All Rights Reserved.

#include "Settings/CustomSettings/ArenaSettingValueDiscrete_OverallQuality.h"

#include "Engine/Engine.h"
#include "Performance/ArenaPerformanceSettings.h"
#include "Settings/ArenaSettingsLocal.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaSettingValueDiscrete_OverallQuality)

#define LOCTEXT_NAMESPACE "ArenaSettings"

UArenaSettingValueDiscrete_OverallQuality::UArenaSettingValueDiscrete_OverallQuality()
{
}

void UArenaSettingValueDiscrete_OverallQuality::OnInitialized()
{
	Super::OnInitialized();

	UArenaSettingsLocal* UserSettings = UArenaSettingsLocal::Get();
	const int32 MaxQualityLevel = UserSettings->GetMaxSupportedOverallQualityLevel();

	auto AddOptionIfPossible = [&](int Index, FText&& Value) { if ((MaxQualityLevel < 0) || (Index <= MaxQualityLevel)) { Options.Add(Value); }};

	AddOptionIfPossible(0, LOCTEXT("VideoQualityOverall_Low", "Low"));
	AddOptionIfPossible(1, LOCTEXT("VideoQualityOverall_Medium", "Medium"));
	AddOptionIfPossible(2, LOCTEXT("VideoQualityOverall_High", "High"));
	AddOptionIfPossible(3, LOCTEXT("VideoQualityOverall_Epic", "Epic"));

	OptionsWithCustom = Options;
	OptionsWithCustom.Add(LOCTEXT("VideoQualityOverall_Custom", "Custom"));

	const int32 LowestQualityWithFrameRateLimit = UserSettings->GetLowestQualityWithFrameRateLimit();
	if (Options.IsValidIndex(LowestQualityWithFrameRateLimit))
	{
		SetWarningRichText(FText::Format(LOCTEXT("OverallQuality_Mobile_ImpactsFramerate", "Setting quality to {0} or higher may limit your frame rate."), Options[LowestQualityWithFrameRateLimit]));
	}
}

void UArenaSettingValueDiscrete_OverallQuality::RecommendQuality(UGameSetting* Action, ULocalPlayer* Player)
{
	UArenaSettingsLocal* Settings = UArenaSettingsLocal::Get();
	if (UArenaPlatformSpecificRenderingSettings::Get()->FramePacingMode == EArenaFramePacingMode::MobileStyle)
	{
		Settings->ResetToMobileDeviceDefaults();
	}
	else
	{
		// Preview the recommended channels without writing benchmark results into the saved configuration.
		Settings->ScalabilityQuality = Scalability::BenchmarkQualityLevels();
	}

	NotifySettingChanged(EGameSettingChangeReason::Change);
}

void UArenaSettingValueDiscrete_OverallQuality::OnSettingChanged(EGameSettingChangeReason Reason)
{
	Super::OnSettingChanged(Reason);
	if (Reason != EGameSettingChangeReason::DependencyChanged)
	{
		UArenaSettingsLocal::Get()->ApplyScalabilitySettings();
	}
}

void UArenaSettingValueDiscrete_OverallQuality::StoreInitial()
{
	// Presets and the hardware benchmark also change channels without individual rows.
	InitialQuality = UArenaSettingsLocal::Get()->ScalabilityQuality;
}

bool UArenaSettingValueDiscrete_OverallQuality::HasChangedFromInitial() const
{
	return UArenaSettingsLocal::Get()->ScalabilityQuality != InitialQuality;
}

void UArenaSettingValueDiscrete_OverallQuality::ResetToDefault()
{
	SetDiscreteOptionByIndex(GetDiscreteOptionDefaultIndex());
}

void UArenaSettingValueDiscrete_OverallQuality::RestoreToInitial()
{
	UArenaSettingsLocal::Get()->ScalabilityQuality = InitialQuality;
	NotifySettingChanged(EGameSettingChangeReason::RestoreToInitial);
}

void UArenaSettingValueDiscrete_OverallQuality::SetDiscreteOptionByIndex(int32 Index)
{
	if (Options.IsValidIndex(Index) && Index != GetDiscreteOptionIndex())
	{
		UArenaSettingsLocal::Get()->SetOverallScalabilityLevel(Index);
		NotifySettingChanged(EGameSettingChangeReason::Change);
	}
}

int32 UArenaSettingValueDiscrete_OverallQuality::GetDiscreteOptionDefaultIndex() const
{
	return FMath::Min(Scalability::DefaultQualityLevel, Options.Num() - 1);
}

int32 UArenaSettingValueDiscrete_OverallQuality::GetDiscreteOptionIndex() const
{
	const int32 OverallQualityLevel = GetOverallQualityLevel();
	if (!Options.IsValidIndex(OverallQualityLevel))
	{
		return GetCustomOptionIndex();
	}

	return OverallQualityLevel;
}

TArray<FText> UArenaSettingValueDiscrete_OverallQuality::GetDiscreteOptions() const
{
	const int32 OverallQualityLevel = GetOverallQualityLevel();
	if (!Options.IsValidIndex(OverallQualityLevel))
	{
		return OptionsWithCustom;
	}
	else
	{
		return Options;
	}
}

int32 UArenaSettingValueDiscrete_OverallQuality::GetCustomOptionIndex() const
{
	return OptionsWithCustom.Num() - 1;
}

int32 UArenaSettingValueDiscrete_OverallQuality::GetOverallQualityLevel() const
{
	const UGameUserSettings* UserSettings = CastChecked<const UGameUserSettings>(GEngine->GetGameUserSettings());
	return UserSettings->GetOverallScalabilityLevel();
}

#undef LOCTEXT_NAMESPACE
