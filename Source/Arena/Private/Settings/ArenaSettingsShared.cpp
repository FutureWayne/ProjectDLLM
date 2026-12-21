// Copyright Ludens Studio. All Rights Reserved.

#include "Settings/ArenaSettingsShared.h"

#include "CommonInputSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Framework/Application/SlateApplication.h"
#include "Settings/ArenaSettingsLocal.h"
#include "Internationalization/Culture.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Player/ArenaLocalPlayer.h"
#include "Rendering/SlateRenderer.h"
#include "EnhancedInputSubsystems.h"
#include "UserSettings/EnhancedInputUserSettings.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaSettingsShared)

static FString SHARED_SETTINGS_SLOT_NAME = TEXT("SharedGameSettings");

namespace ArenaSettingsSharedCVars
{
	static float DefaultGamepadLeftStickInnerDeadZone = 0.25f;
	static FAutoConsoleVariableRef CVarGamepadLeftStickInnerDeadZone(
		TEXT("gpad.DefaultLeftStickInnerDeadZone"),
		DefaultGamepadLeftStickInnerDeadZone,
		TEXT("Gamepad left stick inner deadzone")
	);

	static float DefaultGamepadRightStickInnerDeadZone = 0.25f;
	static FAutoConsoleVariableRef CVarGamepadRightStickInnerDeadZone(
		TEXT("gpad.DefaultRightStickInnerDeadZone"),
		DefaultGamepadRightStickInnerDeadZone,
		TEXT("Gamepad right stick inner deadzone")
	);	
}

UArenaSettingsShared::UArenaSettingsShared()
{
	GamepadMoveStickDeadZone = ArenaSettingsSharedCVars::DefaultGamepadLeftStickInnerDeadZone;
	GamepadLookStickDeadZone = ArenaSettingsSharedCVars::DefaultGamepadRightStickInnerDeadZone;
}

int32 UArenaSettingsShared::GetLatestDataVersion() const
{
	// 0 = before subclassing ULocalPlayerSaveGame
	// 1 = first proper version
	// 2 = per-player game language
	return 2;
}

UArenaSettingsShared* UArenaSettingsShared::CreateTemporarySettings(const UArenaLocalPlayer* LocalPlayer)
{
	// This is not loaded from disk but should be set up to save
	UArenaSettingsShared* SharedSettings = Cast<UArenaSettingsShared>(CreateNewSaveGameForLocalPlayer(UArenaSettingsShared::StaticClass(), LocalPlayer, SHARED_SETTINGS_SLOT_NAME));

	SharedSettings->ApplySettings();

	return SharedSettings;
}

UArenaSettingsShared* UArenaSettingsShared::LoadOrCreateSettings(const UArenaLocalPlayer* LocalPlayer)
{
	// This will stall the main thread while it loads
	UArenaSettingsShared* SharedSettings = Cast<UArenaSettingsShared>(LoadOrCreateSaveGameForLocalPlayer(UArenaSettingsShared::StaticClass(), LocalPlayer, SHARED_SETTINGS_SLOT_NAME));

	SharedSettings->ApplySettings();

	return SharedSettings;
}

bool UArenaSettingsShared::AsyncLoadOrCreateSettings(const UArenaLocalPlayer* LocalPlayer, FOnSettingsLoadedEvent Delegate)
{
	FOnLocalPlayerSaveGameLoadedNative Lambda = FOnLocalPlayerSaveGameLoadedNative::CreateLambda([Delegate]
		(ULocalPlayerSaveGame* LoadedSave)
		{
			UArenaSettingsShared* LoadedSettings = CastChecked<UArenaSettingsShared>(LoadedSave);
			
			LoadedSettings->ApplySettings();

			Delegate.ExecuteIfBound(LoadedSettings);
		});

	return ULocalPlayerSaveGame::AsyncLoadOrCreateSaveGameForLocalPlayer(UArenaSettingsShared::StaticClass(), LocalPlayer, SHARED_SETTINGS_SLOT_NAME, Lambda);
}

void UArenaSettingsShared::SaveSettings()
{
	// Schedule an async save because it's okay if it fails
	AsyncSaveGameToSlotForLocalPlayer();

	// TODO_BH: Move this to the serialize function instead with a bumped version number
	if (UEnhancedInputLocalPlayerSubsystem* System = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(OwningPlayer))
	{
		if (UEnhancedInputUserSettings* InputSettings = System->GetUserSettings())
		{
			InputSettings->AsyncSaveSettings();
		}
	}
}

void UArenaSettingsShared::ApplySettings()
{
	ApplySubtitleSettings();
	ApplyColorVisionSettings();
	ApplyForceFeedback();
	ApplyBackgroundAudioSettings();
	ApplyCultureSettings();
	UArenaSettingsLocal::Get()->ApplyAudioOutputDevice(OwningPlayer);

	if (UCommonInputSubsystem* Input = UCommonInputSubsystem::Get(OwningPlayer))
	{
		Input->SetGamepadInputType(UArenaSettingsLocal::Get()->GetControllerPlatform());
	}

	if (UEnhancedInputLocalPlayerSubsystem* System = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(OwningPlayer))
	{
		if (UEnhancedInputUserSettings* InputSettings = System->GetUserSettings())
		{
			InputSettings->ApplySettings();
		}
	}
}

void UArenaSettingsShared::SetColorBlindStrength(int32 InColorBlindStrength)
{
	InColorBlindStrength = FMath::Clamp(InColorBlindStrength, 0, 10);
	if (ColorBlindStrength != InColorBlindStrength)
	{
		ChangeValueAndDirty(ColorBlindStrength, InColorBlindStrength);
		ApplyColorVisionSettings();
	}
}

int32 UArenaSettingsShared::GetColorBlindStrength() const
{
	return ColorBlindStrength;
}

void UArenaSettingsShared::SetColorBlindMode(EColorBlindMode InMode)
{
	if (ColorBlindMode != InMode)
	{
		ChangeValueAndDirty(ColorBlindMode, InMode);
		ApplyColorVisionSettings();
	}
}

EColorBlindMode UArenaSettingsShared::GetColorBlindMode() const
{
	return ColorBlindMode;
}

//////////////////////////////////////////////////////////////////////

void UArenaSettingsShared::SetAllowAudioInBackgroundSetting(EArenaAllowBackgroundAudioSetting NewValue)
{
	if (ChangeValueAndDirty(AllowAudioInBackground, NewValue))
	{
		ApplyBackgroundAudioSettings();
	}
}

void UArenaSettingsShared::ApplyBackgroundAudioSettings()
{
	if (OwningPlayer && OwningPlayer->IsPrimaryPlayer())
	{
		FApp::SetUnfocusedVolumeMultiplier((AllowAudioInBackground != EArenaAllowBackgroundAudioSetting::Off) ? 1.0f : 0.0f);
	}
}

//////////////////////////////////////////////////////////////////////

TConstArrayView<FArenaGameLanguage> UArenaSettingsShared::GetGameLanguages()
{
	// Autonyms stay readable regardless of the current language.
	static const FArenaGameLanguage Languages[] =
	{
		{ TEXT("en"), INVTEXT("English") },
		{ TEXT("zh-Hans"), INVTEXT("简体中文") }
	};
	return Languages;
}

TArray<FText> UArenaSettingsShared::GetGameLanguageNames()
{
	TArray<FText> Names;
	for (const FArenaGameLanguage& Language : GetGameLanguages())
	{
		Names.Add(Language.NativeName);
	}
	return Names;
}

int32 UArenaSettingsShared::ResolveGameLanguageIndex(const FString& RequestedCulture)
{
	FInternationalization& I18N = FInternationalization::Get();
	const FString Requested = RequestedCulture.IsEmpty() ? I18N.GetDefaultLanguage()->GetName() : RequestedCulture;
	const TConstArrayView<FArenaGameLanguage> Languages = GetGameLanguages();
	for (const FString& Candidate : I18N.GetPrioritizedCultureNames(Requested))
	{
		const int32 Index = Languages.IndexOfByPredicate([&Candidate](const FArenaGameLanguage& Language)
		{
			return Language.Culture == Candidate;
		});
		if (Index != INDEX_NONE && I18N.IsCultureAllowed(Candidate))
		{
			return Index;
		}
	}

	return 0;
}

static bool HasGameLanguageOverride()
{
	FString Override;
	return FParse::Value(FCommandLine::Get(), TEXT("LANGUAGE="), Override)
		|| FParse::Value(FCommandLine::Get(), TEXT("CULTURE="), Override);
}

bool UArenaSettingsShared::ShouldChooseLanguageOnStartup() const
{
	return OwningPlayer && OwningPlayer->IsPrimaryPlayer() && !WasLoaded() && PreferredLanguage.IsEmpty()
		&& !HasGameLanguageOverride();
}

void UArenaSettingsShared::ApplyCultureSettings()
{
	const bool bChanged = bResetToDefaultCulture || !PendingCulture.IsEmpty();
	if (!OwningPlayer || !OwningPlayer->IsPrimaryPlayer() || (bAppliedInitialLanguage && !bChanged))
	{
		return;
	}

	if (!bAppliedInitialLanguage && GetSavedDataVersion() < 2)
	{
		// Older saves used the process-wide culture override in GameUserSettings.ini.
		GConfig->GetString(TEXT("Internationalization"), TEXT("Culture"), PreferredLanguage, GGameUserSettingsIni);
	}
	bAppliedInitialLanguage = true;

	if (bChanged)
	{
		PreferredLanguage = bResetToDefaultCulture ? FString() : PendingCulture;
		ResetCultureToCurrentSettings();
		if (GConfig->RemoveKey(TEXT("Internationalization"), TEXT("Culture"), GGameUserSettingsIni))
		{
			GConfig->Flush(false, GGameUserSettingsIni);
		}
	}
	else if (HasGameLanguageOverride())
	{
		return;
	}

	const FString& Language = GetGameLanguages()[ResolveGameLanguageIndex(PreferredLanguage)].Culture;
#if WITH_EDITOR
	if (GIsEditor)
	{
		FTextLocalizationManager& Localization = FTextLocalizationManager::Get();
		// The editor restores its preview automatically on EndPIE.
		if (Localization.ShouldGameLocalizationPreviewAutoEnable())
		{
			Localization.EnableGameLocalizationPreview(Language);
		}
		return;
	}
#endif

	FInternationalization& I18N = FInternationalization::Get();
	if (I18N.GetCurrentLanguage()->GetName() != Language)
	{
		I18N.SetCurrentLanguage(Language);
	}
}

void UArenaSettingsShared::ResetCultureToCurrentSettings()
{
	ClearPendingCulture();
	bResetToDefaultCulture = false;
}

const FString& UArenaSettingsShared::GetPendingCulture() const
{
	return PendingCulture;
}

void UArenaSettingsShared::SetPendingCulture(const FString& NewCulture)
{
	PendingCulture = NewCulture;
	bResetToDefaultCulture = false;
	bIsDirty = true;
}

void UArenaSettingsShared::ClearPendingCulture()
{
	PendingCulture.Reset();
}

void UArenaSettingsShared::ResetToDefaultCulture()
{
	ClearPendingCulture();
	bResetToDefaultCulture = true;
	bIsDirty = true;
}

//////////////////////////////////////////////////////////////////////

void UArenaSettingsShared::SetSubtitlesEnabled(bool bEnabled)
{
	ChangeValueAndDirty(bSubtitlesEnabled, bEnabled);
	ApplySubtitleSettings();
}

void UArenaSettingsShared::ApplySubtitleSettings() const
{
	if (OwningPlayer && OwningPlayer->IsPrimaryPlayer() && GEngine && !GEngine->bSubtitlesForcedOff)
	{
		UGameplayStatics::SetSubtitlesEnabled(bSubtitlesEnabled);
	}
}

void UArenaSettingsShared::ApplyColorVisionSettings() const
{
	if (OwningPlayer && OwningPlayer->IsPrimaryPlayer() && FSlateApplication::IsInitialized())
	{
		if (FSlateRenderer* Renderer = FSlateApplication::Get().GetRenderer())
		{
			Renderer->SetColorVisionDeficiencyType(static_cast<EColorVisionDeficiency>(ColorBlindMode), ColorBlindStrength, true, false);
		}
	}
}

void UArenaSettingsShared::SetForceFeedbackEnabled(bool bEnabled)
{
	ChangeValueAndDirty(bForceFeedbackEnabled, bEnabled);
	ApplyForceFeedback();
}

void UArenaSettingsShared::ApplyForceFeedback() const
{
	if (OwningPlayer && OwningPlayer->PlayerController)
	{
		OwningPlayer->PlayerController->bForceFeedbackEnabled = bForceFeedbackEnabled;
	}
}

FVector2D UArenaSettingsShared::GetGamepadLookDelta(FVector2D Stick, bool bTargeting, float DeltaSeconds) const
{
	const EArenaGamepadSensitivity Preset = bTargeting ? GamepadTargetingSensitivityPreset : GamepadLookSensitivityPreset;
	const int32 Level = FMath::Clamp(static_cast<int32>(Preset), 1, static_cast<int32>(EArenaGamepadSensitivity::Insane));
	// Preserve the original full-stick turn at 60 Hz for Normal, independent of render frame rate.
	const float Speed = 60.0f * Level / static_cast<int32>(EArenaGamepadSensitivity::Normal);
	Stick.X *= bGamepadInvertHorizontalAxis ? -1.0 : 1.0;
	Stick.Y *= bGamepadInvertVerticalAxis ? -1.0 : 1.0;
	return Stick * (Speed * DeltaSeconds);
}
