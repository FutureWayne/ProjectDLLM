// Copyright Epic Games, Inc. All Rights Reserved.

#include "Settings/CustomSettings/ArenaSettingValueDiscrete_Language.h"

#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Player/ArenaLocalPlayer.h"
#include "Settings/ArenaSettingsShared.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaSettingValueDiscrete_Language)

UArenaSettingValueDiscrete_Language::UArenaSettingValueDiscrete_Language()
{
}

void UArenaSettingValueDiscrete_Language::OnInitialized()
{
	Super::OnInitialized();
	StoreInitial();
}

int32 UArenaSettingValueDiscrete_Language::GetDiscreteOptionDefaultIndex() const
{
	return UArenaSettingsShared::ResolveGameLanguageIndex(FString());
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
	SetDiscreteOptionByIndex(GetDiscreteOptionDefaultIndex());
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
	const TConstArrayView<FArenaGameLanguage> Languages = UArenaSettingsShared::GetGameLanguages();
	if (!Languages.IsValidIndex(Index))
	{
		return;
	}

	UArenaSettingsShared* Settings = CastChecked<UArenaLocalPlayer>(LocalPlayer)->GetSharedSettings();
	if (Index == InitialIndex)
	{
		Settings->ResetCultureToCurrentSettings();
	}
	else
	{
		Settings->SetPendingCulture(Languages[Index].Culture);
	}

	NotifySettingChanged(EGameSettingChangeReason::Change);
}

int32 UArenaSettingValueDiscrete_Language::GetDiscreteOptionIndex() const
{
	const UArenaSettingsShared* Settings = CastChecked<UArenaLocalPlayer>(LocalPlayer)->GetSharedSettings();
	if (Settings->ShouldResetToDefaultCulture())
	{
		return GetDiscreteOptionDefaultIndex();
	}

	const FString& Pending = Settings->GetPendingCulture();
	if (!Pending.IsEmpty())
	{
		return UArenaSettingsShared::ResolveGameLanguageIndex(Pending);
	}

	// In PIE the editor language is independent of game localization preview.
#if WITH_EDITOR
	if (GIsEditor)
	{
		return UArenaSettingsShared::ResolveGameLanguageIndex(Settings->GetPreferredLanguage());
	}
#endif
	return UArenaSettingsShared::ResolveGameLanguageIndex(FInternationalization::Get().GetCurrentLanguage()->GetName());
}

TArray<FText> UArenaSettingValueDiscrete_Language::GetDiscreteOptions() const
{
	return UArenaSettingsShared::GetGameLanguageNames();
}
