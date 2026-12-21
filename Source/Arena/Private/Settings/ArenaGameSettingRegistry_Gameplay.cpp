// Copyright Ludens Studio. All Rights Reserved.

#include "Settings/ArenaGameSettingRegistry.h"

#include "GameSettingCollection.h"
#include "Engine/Engine.h"
#include "EditCondition/WhenPlayingAsPrimaryPlayer.h"
#include "EditCondition/WhenCondition.h"
#include "Settings/ArenaSettingsShared.h"
#include "Settings/CustomSettings/ArenaSettingValueDiscrete_Language.h"
#include "Settings/ArenaSettingsLocal.h"
#include "GameSettingValueDiscreteDynamic.h"
#include "Player/ArenaLocalPlayer.h"

#define LOCTEXT_NAMESPACE "Arena"

UGameSettingCollection* UArenaGameSettingRegistry::InitializeGameplaySettings(UArenaLocalPlayer* InLocalPlayer)
{
	UGameSettingCollection* Screen = NewObject<UGameSettingCollection>();
	Screen->SetDevName(TEXT("GameplayCollection"));
	Screen->SetDisplayName(LOCTEXT("GameplayCollection_Name", "Gameplay"));
	Screen->Initialize(InLocalPlayer);

	{
		UGameSettingCollection* LanguageSection = NewObject<UGameSettingCollection>();
		LanguageSection->SetDevName(TEXT("LanguageCollection"));
		LanguageSection->SetDisplayName(LOCTEXT("LanguageCollection_Name", "Language"));
		Screen->AddSetting(LanguageSection);

		UArenaSettingValueDiscrete_Language* Language = NewObject<UArenaSettingValueDiscrete_Language>();
		Language->SetDevName(TEXT("Language"));
		Language->SetDisplayName(LOCTEXT("LanguageSetting_Name", "Game Language"));
		Language->SetDescriptionRichText(LOCTEXT("LanguageSetting_Description", "Select a language for menus and match information. Apply to switch immediately."));
		Language->AddEditCondition(FWhenPlayingAsPrimaryPlayer::Get());
		LanguageSection->AddSetting(Language);
	}

	{
		UGameSettingCollection* Accessibility = NewObject<UGameSettingCollection>();
		Accessibility->SetDevName(TEXT("AccessibilityCollection"));
		Accessibility->SetDisplayName(LOCTEXT("Accessibility", "Accessibility"));
		Screen->AddSetting(Accessibility);
		UGameSettingValueDiscreteDynamic_Enum* Mode = nullptr;
		{
			UGameSettingValueDiscreteDynamic_Bool* Setting = NewObject<UGameSettingValueDiscreteDynamic_Bool>();
			Setting->SetDevName(TEXT("Subtitles"));
			Setting->SetDisplayName(LOCTEXT("Subtitles", "Subtitles"));
			Setting->SetDescriptionRichText(LOCTEXT("SubtitlesDetails", "Show subtitles for dialogue that includes timed captions."));
			Setting->SetDynamicGetter(GET_SHARED_SETTINGS_FUNCTION_PATH(GetSubtitlesEnabled));
			Setting->SetDynamicSetter(GET_SHARED_SETTINGS_FUNCTION_PATH(SetSubtitlesEnabled));
			Setting->SetDefaultValue(GetDefault<UArenaSettingsShared>()->GetSubtitlesEnabled());
			Setting->AddEditCondition(FWhenPlayingAsPrimaryPlayer::Get());
			Setting->AddEditCondition(MakeShared<FWhenCondition>([](const ULocalPlayer*, FGameSettingEditableState& State)
			{
				if (!GEngine || GEngine->bSubtitlesForcedOff)
				{
					State.Disable(LOCTEXT("NoSubtitles", "Subtitles are disabled by this build."));
				}
			}));
			Accessibility->AddSetting(Setting);
		}


		//----------------------------------------------------------------------------------
		{
			UGameSettingValueDiscreteDynamic_Enum* Setting = NewObject<UGameSettingValueDiscreteDynamic_Enum>();
			Setting->SetDevName(TEXT("ColorBlindMode"));
			Setting->SetDisplayName(LOCTEXT("ColorBlindMode_Name", "Color Blind Mode"));
			Setting->SetDescriptionRichText(LOCTEXT("ColorBlindMode_Description", "Choose a color correction mode. Compare the sample images to find the clearest match."));

			Setting->SetDynamicGetter(GET_SHARED_SETTINGS_FUNCTION_PATH(GetColorBlindMode));
			Setting->SetDynamicSetter(GET_SHARED_SETTINGS_FUNCTION_PATH(SetColorBlindMode));
			Setting->SetDefaultValue(GetDefault<UArenaSettingsShared>()->GetColorBlindMode());
			Setting->AddEnumOption(EColorBlindMode::Off, LOCTEXT("ColorBlindRotatorSettingOff", "Off"));
			Setting->AddEnumOption(EColorBlindMode::Deuteranope, LOCTEXT("ColorBlindRotatorSettingDeuteranope", "Deuteranope"));
			Setting->AddEnumOption(EColorBlindMode::Protanope, LOCTEXT("ColorBlindRotatorSettingProtanope", "Protanope"));
			Setting->AddEnumOption(EColorBlindMode::Tritanope, LOCTEXT("ColorBlindRotatorSettingTritanope", "Tritanope"));

			Setting->AddEditCondition(FWhenPlayingAsPrimaryPlayer::Get());

			Accessibility->AddSetting(Setting);
			Mode = Setting;
		}
		//----------------------------------------------------------------------------------
		{
			UGameSettingValueDiscreteDynamic_Number* Setting = NewObject<UGameSettingValueDiscreteDynamic_Number>();
			Setting->SetDevName(TEXT("ColorBlindStrength"));
			Setting->AddEditDependency(Mode);
			Setting->AddEditCondition(MakeShared<FWhenCondition>([](const ULocalPlayer* Player, FGameSettingEditableState& State)
			{
				if (CastChecked<UArenaLocalPlayer>(Player)->GetSharedSettings()->GetColorBlindMode() == EColorBlindMode::Off)
				{
					State.Disable(LOCTEXT("EnableColorCorrection", "Choose a color blind mode to adjust its strength."));
				}
			}));
			Setting->SetDisplayName(LOCTEXT("ColorBlindStrength_Name", "Color Blind Strength"));
			Setting->SetDescriptionRichText(LOCTEXT("ColorBlindStrength_Description", "Set the amount of color correction. A strength of zero leaves colors unchanged."));

			Setting->SetDynamicGetter(GET_SHARED_SETTINGS_FUNCTION_PATH(GetColorBlindStrength));
			Setting->SetDynamicSetter(GET_SHARED_SETTINGS_FUNCTION_PATH(SetColorBlindStrength));
			Setting->SetDefaultValue(GetDefault<UArenaSettingsShared>()->GetColorBlindStrength());
			for (int32 Index = 0; Index <= 10; Index++)
			{
				Setting->AddOption(Index, FText::AsNumber(Index));
			}

			Setting->AddEditCondition(FWhenPlayingAsPrimaryPlayer::Get());

			Accessibility->AddSetting(Setting);
		}
	}

	return Screen;
}

#undef LOCTEXT_NAMESPACE
