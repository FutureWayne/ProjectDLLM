// Copyright Epic Games, Inc. All Rights Reserved.

#include "Settings/CustomSettings/ArenaSettingValueDiscrete_Language.h"

#include "Internationalization/Culture.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Player/ArenaLocalPlayer.h"
#include "Settings/ArenaSettingsShared.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaSettingValueDiscrete_Language)

#define LOCTEXT_NAMESPACE "Arena"

static const int32 SettingSystemDefaultLanguageIndex = 0;

UArenaSettingValueDiscrete_Language::UArenaSettingValueDiscrete_Language()
{
}

void UArenaSettingValueDiscrete_Language::OnInitialized()
{
	Super::OnInitialized();

	const TArray<FString> AllCultureNames = FTextLocalizationManager::Get().GetLocalizedCultureNames(ELocalizationLoadFlags::Game);
	for (const FString& CultureName : AllCultureNames)
	{
		if (FInternationalization::Get().IsCultureAllowed(CultureName))
		{
			AvailableCultureNames.Add(CultureName);
		}
	}

	AvailableCultureNames.Sort();
	AvailableCultureNames.Insert(TEXT(""), SettingSystemDefaultLanguageIndex);
	StoreInitial();
}

void UArenaSettingValueDiscrete_Language::OnGatherEditState(FGameSettingEditableState& InOutEditState) const
{
	Super::OnGatherEditState(InOutEditState);
	if (AvailableCultureNames.Num() <= 1)
	{
		InOutEditState.Disable(LOCTEXT("SingleLanguage", "Only the system language is available in this build."));
	}
}

int32 UArenaSettingValueDiscrete_Language::GetDiscreteOptionDefaultIndex() const
{
	return SettingSystemDefaultLanguageIndex;
}

void UArenaSettingValueDiscrete_Language::StoreInitial()
{
	InitialIndex = GetDiscreteOptionIndex();
}

bool UArenaSettingValueDiscrete_Language::HasChangedFromInitial() const
{
	return GetDiscreteOptionIndex() != InitialIndex;
}

void UArenaSettingValueDiscrete_Language::ResetToDefault()
{
	SetDiscreteOptionByIndex(SettingSystemDefaultLanguageIndex);
}

void UArenaSettingValueDiscrete_Language::RestoreToInitial()
{
	if (UArenaSettingsShared* Settings = CastChecked<UArenaLocalPlayer>(LocalPlayer)->GetSharedSettings())
	{
		Settings->ResetCultureToCurrentSettings();
		NotifySettingChanged(EGameSettingChangeReason::RestoreToInitial);
	}
}

void UArenaSettingValueDiscrete_Language::SetDiscreteOptionByIndex(int32 Index)
{
	if (UArenaSettingsShared* Settings = CastChecked<UArenaLocalPlayer>(LocalPlayer)->GetSharedSettings())
	{
		if (Index == InitialIndex)
		{
			Settings->ResetCultureToCurrentSettings();
		}
		else if (Index == SettingSystemDefaultLanguageIndex)
		{
			Settings->ResetToDefaultCulture();
		}
		else if (AvailableCultureNames.IsValidIndex(Index))
		{
			Settings->SetPendingCulture(AvailableCultureNames[Index]);
		}
		
		NotifySettingChanged(EGameSettingChangeReason::Change);
	}
}

int32 UArenaSettingValueDiscrete_Language::GetDiscreteOptionIndex() const
{
	if (const UArenaSettingsShared* Settings = CastChecked<UArenaLocalPlayer>(LocalPlayer)->GetSharedSettings())
	{
		if (Settings->ShouldResetToDefaultCulture())
		{
			return SettingSystemDefaultLanguageIndex;
		}

		const FString& PendingCulture = Settings->GetPendingCulture().IsEmpty() ? Settings->GetPreferredLanguage() : Settings->GetPendingCulture();
		if (PendingCulture.IsEmpty())
		{
			return SettingSystemDefaultLanguageIndex;
		}

		// Try to find an exact match.
		{
			const int32 ExactMatchIndex = AvailableCultureNames.IndexOfByKey(PendingCulture);
			if (ExactMatchIndex != INDEX_NONE)
			{
				return ExactMatchIndex;
			}
		}

		// Try to find a prioritized match (eg, allowing "en-US" to show as "en" in the UI)
		const TArray<FString> PrioritizedPendingCultures = FInternationalization::Get().GetPrioritizedCultureNames(PendingCulture);
		for (int32 i = 0; i < AvailableCultureNames.Num(); ++i)
		{
			if (PrioritizedPendingCultures.Contains(AvailableCultureNames[i]))
			{
				return i;
			}
		}
	}

	return 0;
}

TArray<FText> UArenaSettingValueDiscrete_Language::GetDiscreteOptions() const
{
	TArray<FText> Options;

	for (const FString& CultureName : AvailableCultureNames)
	{
		if (CultureName.IsEmpty())
		{
			Options.Add(LOCTEXT("OnlySystemLanguage", "System Default"));
		}
		else
		{
			FCulturePtr Culture = FInternationalization::Get().GetCulture(CultureName);
			if (ensureMsgf(Culture, TEXT("Unable to find Culture '%s'!"), *CultureName))
			{
				// Keep each language recognizable even if the player cannot read the current one.
				Options.Add(FText::FromString(Culture->GetNativeName()));
			}
		}
	}

	return Options;
}

#undef LOCTEXT_NAMESPACE
