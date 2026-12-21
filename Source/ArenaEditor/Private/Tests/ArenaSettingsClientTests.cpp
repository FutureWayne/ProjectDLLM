// Copyright Ludens Studio. All Rights Reserved.

#include "Tests/ArenaSettingsClientTests.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio/ArenaAudioSettings.h"
#include "AudioDeviceManager.h"
#include "AudioMixer.h"
#include "AudioMixerDevice.h"
#include "AudioModulationStatics.h"
#include "CommonButtonBase.h"
#include "CommonRotator.h"
#include "CommonTabListWidgetBase.h"
#include "Components/AudioComponent.h"
#include "Components/DynamicEntryBox.h"
#include "Components/ListView.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EnhancedInputDeveloperSettings.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "GameSettingRegistry.h"
#include "GameSettingValueDiscreteDynamic.h"
#include "GameSettingValueScalar.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Input/Events.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Kismet/GameplayStatics.h"
#include "Messaging/CommonGameDialog.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Optional.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Player/ArenaLocalPlayer.h"
#include "PrimaryGameLayout.h"
#include "Settings/ArenaSettingsLocal.h"
#include "Settings/ArenaSettingsShared.h"
#include "Settings/CustomSettings/ArenaSettingKeyboardInput.h"
#include "Settings/CustomSettings/ArenaSettingValueDiscrete_Language.h"
#include "Sound/SoundBase.h"
#include "SoundControlBus.h"
#include "UI/ArenaConfirmationScreen.h"
#include "UI/ArenaSettingScreen.h"
#include "UI/ArenaStartupWidget.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UObjectIterator.h"
#include "UObject/UnrealType.h"
#include "UnrealClient.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Widgets/GameSettingPanel.h"
#include "Widgets/Misc/GameSettingPressAnyKey.h"
#include "Widgets/Misc/KeyAlreadyBoundWarning.h"

namespace ArenaSettingsClientTests
{
	UArenaLocalPlayer* GetPlayer()
	{
		UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
		return World ? Cast<UArenaLocalPlayer>(World->GetFirstLocalPlayerFromController()) : nullptr;
	}

	UArenaSettingScreen* PushSettings(UPrimaryGameLayout* Layout)
	{
		UClass* SettingsClass = LoadClass<UArenaSettingScreen>(nullptr,
			TEXT("/Game/UI/Settings/W_ArenaSettingScreen.W_ArenaSettingScreen_C"));
		return SettingsClass ? Layout->PushWidgetToLayerStack<UArenaSettingScreen>(
			FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Menu")), SettingsClass) : nullptr;
	}

	UGameSettingPanel* SelectTab(UArenaSettingScreen* Screen, FName Tab)
	{
		UCommonTabListWidgetBase* Tabs = Cast<UCommonTabListWidgetBase>(Screen->GetWidgetFromName(TEXT("TopSettingsTabs")));
		return Tabs && Tabs->SelectTabByID(Tab) ? Cast<UGameSettingPanel>(Screen->GetWidgetFromName(TEXT("Settings_Panel"))) : nullptr;
	}

	void PressKey(const FKey& Key)
	{
		const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
		FSlateApplication::Get().ProcessKeyDownEvent(Event);
		FSlateApplication::Get().ProcessKeyUpEvent(Event);
	}

	// Keep both migrated values and real saves out of the user's configuration.
	struct FScopedSettingsIni
	{
		const FString Previous = GGameUserSettingsIni;
		const FString CommandLine = FCommandLine::Get();
		FString Filename = FPaths::CreateTempFilename(*FPaths::AutomationTransientDir(), TEXT("ArenaSettings"), TEXT(".ini"));

		explicit FScopedSettingsIni(const TCHAR* Arguments = FCommandLine::Get())
		{
			// SaveSettings reloads the window positions and re-resolves the ini path before writing.
			FPaths::MakeStandardFilename(Filename);
			FCommandLine::Set(*FString::Printf(TEXT("-GameUserSettingsINI=\"%s\" %s"), *Filename, Arguments));
			GGameUserSettingsIni = Filename;
			UGameUserSettings::LoadConfigIni();
		}

		~FScopedSettingsIni()
		{
			FCommandLine::Set(*CommandLine);
			GGameUserSettingsIni = Previous;
			GConfig->UnloadFile(Filename);
			IFileManager::Get().Delete(*Filename);
		}
	};

	FString WithoutLanguageOverrides(const TCHAR* Arguments)
	{
		FString Filtered;
		FString Argument;
		FString Override;
		while (*Arguments)
		{
			const TCHAR* Start = Arguments;
			FParse::Token(Arguments, Argument, false);
			if (FParse::Value(*Argument, TEXT("LANGUAGE="), Override) || FParse::Value(*Argument, TEXT("CULTURE="), Override))
			{
				// Token may consume the whitespace on both sides of a switch.
				Filtered.AppendChar(TEXT(' '));
			}
			else
			{
				Filtered.AppendChars(Start, static_cast<int32>(Arguments - Start));
			}
		}
		return Filtered;
	}

	struct FScopedLanguageProfile
	{
		explicit FScopedLanguageProfile(UArenaLocalPlayer* InPlayer)
			: Player(InPlayer)
			, Previous(Player->GetSharedSettings())
		{
			check(SharedProperty);
			FInternationalization::Get().BackupCultureState(OriginalCulture);
			bHadCultureOverride = GConfig->GetString(TEXT("Internationalization"), TEXT("Culture"),
				OriginalCultureOverride, GGameUserSettingsIni);
			Ini.Emplace(*WithoutLanguageOverrides(FCommandLine::Get()));
			GConfig->RemoveKey(TEXT("Internationalization"), TEXT("Culture"), GGameUserSettingsIni);
			SharedProperty->SetObjectPropertyValue_InContainer(Player,
				ULocalPlayerSaveGame::CreateNewSaveGameForLocalPlayer(UArenaSettingsShared::StaticClass(), Player, Slot));
		}

		~FScopedLanguageProfile()
		{
			SharedProperty->SetObjectPropertyValue_InContainer(Player, Previous.Get());
			UGameplayStatics::DeleteGameInSlot(Slot, Previous->GetPlatformUserIndex());

			// Restore the caller's command line and ini before broadcasting the culture change.
			Ini.Reset();
			if (bHadCultureOverride)
			{
				GConfig->SetString(TEXT("Internationalization"), TEXT("Culture"), *OriginalCultureOverride, GGameUserSettingsIni);
			}
			else
			{
				GConfig->RemoveKey(TEXT("Internationalization"), TEXT("Culture"), GGameUserSettingsIni);
			}
			FInternationalization::Get().RestoreCultureState(OriginalCulture);
		}

		UArenaSettingsShared* Reload()
		{
			UArenaSettingsShared* Reloaded = CastChecked<UArenaSettingsShared>(
				ULocalPlayerSaveGame::LoadOrCreateSaveGameForLocalPlayer(UArenaSettingsShared::StaticClass(), Player, Slot));
			SharedProperty->SetObjectPropertyValue_InContainer(Player, Reloaded);
			return Reloaded;
		}

		TOptional<FScopedSettingsIni> Ini;
		FString OriginalCultureOverride;
		bool bHadCultureOverride = false;
		UArenaLocalPlayer* Player;
		TStrongObjectPtr<UArenaSettingsShared> Previous;
		const FObjectProperty* SharedProperty = FindFProperty<FObjectProperty>(UArenaLocalPlayer::StaticClass(), TEXT("SharedSettings"));
		const FString Slot = TEXT("ArenaLanguageTest_") + FGuid::NewGuid().ToString();
		FInternationalization::FCultureStateSnapshot OriginalCulture;
	};

	void ConfirmInitialLanguage(UArenaConfirmationScreen& Dialog, FAutomationTestBase& Test)
	{
		UArenaLocalPlayer* Player = CastChecked<UArenaLocalPlayer>(Dialog.GetOwningLocalPlayer());
		UPrimaryGameLayout* Layout = UPrimaryGameLayout::GetPrimaryGameLayout(Player);
		UCommonActivatableWidgetContainerBase* Menu = Layout->GetLayerWidget(FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Menu")));
		UArenaStartupWidget* Startup = Menu ? Cast<UArenaStartupWidget>(Menu->GetActiveWidget()) : nullptr;
		if (!Dialog.IsActivated() || !Startup || Startup->GetStartupSnapshot().State != EArenaStartupState::ChoosingLanguage)
		{
			return;
		}

		UWidget* Focus = Dialog.GetDesiredFocusTarget();
		if (!Focus || !(Focus->HasAnyUserFocus() || Focus->HasFocusedDescendants()))
		{
			return;
		}

		UCommonRotator* Rotator = Cast<UCommonRotator>(Dialog.GetWidgetFromName(TEXT("ChoiceRotator")));
		if (!Test.TestNotNull(TEXT("Language selector after pressing a key"), Rotator))
		{
			return;
		}

		FScopedLanguageProfile Profile(Player);
		const int32 InitialIndex = Rotator->GetSelectedIndex();
		PressKey(EKeys::Right);
		Test.TestNotEqual(TEXT("Right cycles to another language"), Rotator->GetSelectedIndex(), InitialIndex);
		PressKey(EKeys::Left);
		Test.TestEqual(TEXT("Left returns to the initial language"), Rotator->GetSelectedIndex(), InitialIndex);
		Test.TestTrue(TEXT("Navigation leaves the profile untouched"), Player->GetSharedSettings()->GetPreferredLanguage().IsEmpty());
		PressKey(EKeys::Enter);
		Test.TestFalse(TEXT("One confirmation dismisses the picker"), Dialog.IsActivated());
		Test.TestNotEqual(TEXT("Confirmation does not require pressing another key"), Startup->GetStartupSnapshot().State,
			EArenaStartupState::WaitingForInput);
	}

	class FAudioApply : public IAutomationLatentCommand
	{
	public:
		explicit FAudioApply(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				Test->AddError(TEXT("Timed out waiting for the audio page, mixer or saves"));
				return Finish();
			}

			UArenaLocalPlayer* Player = GetPlayer();
			UPrimaryGameLayout* Layout = UPrimaryGameLayout::GetPrimaryGameLayout(Player);
			UCommonUIActionRouterBase* Router = ULocalPlayer::GetSubsystem<UCommonUIActionRouterBase>(Player);
			if (!Layout || !Router || Player->GetLocalSettings()->IsChangingAudioOutput())
			{
				return false;
			}

			if (!OriginalSettings.IsValid())
			{
				OriginalSettings.Reset(GEngine->GetGameUserSettings());
				// SaveConfig also copies Config properties to the class defaults.
				SavedDefaults.Reset(NewObject<UGameUserSettings>(GetTransientPackage(), OriginalSettings->GetClass()));
				CopyConfig(SavedDefaults.Get(), OriginalSettings->GetClass()->GetDefaultObject());

				// Give the client a stored resolution different from the actual window, as with -ResX/-ResY.
				GEngine->GameUserSettings = DuplicateObject(OriginalSettings.Get(), GEngine);
				ViewportSize = GEngine->GameViewport->Viewport->GetSizeXY();
				ResolutionRequest = IConsoleManager::Get().FindConsoleVariable(TEXT("r.SetRes"))->GetString();
				Player->GetLocalSettings()->SetScreenResolution(ViewportSize.X == 1280 ? FIntPoint(1600, 900) : FIntPoint(1280, 720));
				Screen = PushSettings(Layout);
				if (!Test->TestNotNull(TEXT("Settings menu"), Screen.Get()))
				{
					return Finish();
				}
				return false;
			}

			if (!Screen.IsValid() || Router->GetLeafmostActivatableWidget() != Screen.Get())
			{
				return false;
			}
			if (!Panel.IsValid())
			{
				Panel = SelectTab(Screen.Get(), TEXT("AudioCollection"));
				return false;
			}

			Audio::FMixerDevice* Mixer = FAudioDeviceManager::GetAudioMixerDeviceFromWorldContext(Player);
			if (!Test->TestTrue(TEXT("Requires a running audio mixer"), Mixer && Mixer->GetAudioMixerPlatform()))
			{
				return Finish();
			}
			const FString MixerId = Mixer->GetAudioMixerPlatform()->GetPlatformDeviceInfo().DeviceId;
			UArenaSettingsShared* Shared = Player->GetSharedSettings();
			if (!bApplied)
			{
				for (UGameSetting* Setting : Panel->GetVisibleSettings())
				{
					if (Setting->GetDevName() == TEXT("AudioOutputDevice"))
					{
						Output = Cast<UGameSettingValueDiscreteDynamic>(Setting);
					}
					else if (Setting->GetDevName() == TEXT("MusicVolume"))
					{
						Music = Cast<UGameSettingValueScalar>(Setting);
					}
				}
				if (!Output.IsValid() || !Music.IsValid())
				{
					return false;
				}

				for (TObjectIterator<UAudioComponent> It; It; ++It)
				{
					if (It->IsPlaying() && GetPathNameSafe(It->GetSound()) == TEXT("/Game/Audio/Music/MUS_Ignition_MidBridge_Loop.MUS_Ignition_MidBridge_Loop"))
					{
						Track = *It;
						break;
					}
				}
				if (!Track.IsValid())
				{
					return false;
				}

				PreviousMixerId = MixerId;
				TargetVolume = Music->GetValue() > 0.5 ? 0.37f : 0.76f;
				Music->SetValue(TargetVolume);
				// Simulate a device that disappeared after enumeration, then let the real mixer reject it.
				Output->SetValueFromString(TEXT("ArenaSettings.MissingDevice"));
				Test->TestFalse(TEXT("The draft does not start a swap"), Player->GetLocalSettings()->IsChangingAudioOutput());
				const FString PreviousSlot = Shared->GetSaveSlotName();
				Shared->SetSaveSlotName(PlayerSlot);
				TGuardValue<FString> InputGuard(GetMutableDefault<UEnhancedInputDeveloperSettings>()->InputSettingsSaveSlotName, InputSlot);
				PressKey(EKeys::F);
				Shared->SetSaveSlotName(PreviousSlot);
				Test->TestEqual(TEXT("Audio Apply uses the isolated ini"), GGameUserSettingsIni, Ini.Filename);
				bApplied = true;
				return false;
			}

			USoundControlBus* Bus = Cast<USoundControlBus>(GetDefault<UArenaAudioSettings>()->MusicVolumeControlBus.TryLoad());
			if (Shared->IsSaveInProgress() || !UGameplayStatics::DoesSaveGameExist(InputSlot, Player->GetLocalPlayerIndex())
				|| !Bus || !FMath::IsNearlyEqual(UAudioModulationStatics::GetModulatorValue(Player, Bus), TargetVolume, 0.001f))
			{
				return false;
			}

			Test->TestTrue(TEXT("The isolated player save completed"), Shared->WasLastSaveSuccessful());
			Test->TestTrue(TEXT("The missing output is reported"), Player->GetLocalSettings()->DidAudioOutputChangeFail());
			Test->TestFalse(TEXT("The selector explains the failure"), Output->GetWarningRichText().IsEmpty());
			Test->TestEqual(TEXT("Mixer stays on the working device"), MixerId, PreviousMixerId);
			Test->TestTrue(TEXT("Menu music continues on the same component"), Track.IsValid() && Track->IsPlaying());
			Test->TestTrue(TEXT("The failed selection rolls back to system default"), Output->GetValueAsString().IsEmpty());
			Test->TestFalse(TEXT("Fallback establishes a clean snapshot"), Output->HasChangedFromInitial());
			FConfigFile Saved;
			Saved.Read(Ini.Filename);
			const FString Section = Player->GetLocalSettings()->GetClass()->GetPathName();
			FString SavedDevice;
			float SavedVolume = 0.0f;
			Saved.GetString(*Section, TEXT("AudioOutputDeviceId"), SavedDevice);
			Test->TestTrue(TEXT("The failed output is not saved"), SavedDevice.IsEmpty());
			Test->TestTrue(TEXT("The music level is saved"), Saved.GetFloat(*Section, TEXT("MusicVolume"), SavedVolume)
				&& FMath::IsNearlyEqual(SavedVolume, TargetVolume));
			Test->TestFalse(TEXT("The applied volume is the undo baseline"), Music->HasChangedFromInitial());
			Test->TestEqual(TEXT("Audio Apply leaves the window intact"), GEngine->GameViewport->Viewport->GetSizeXY(), ViewportSize);
			Test->TestEqual(TEXT("Audio Apply never requests a resize"),
				IConsoleManager::Get().FindConsoleVariable(TEXT("r.SetRes"))->GetString(), ResolutionRequest);
			return Finish();
		}

	private:
		static void CopyConfig(UObject* Destination, const UObject* Source)
		{
			for (TFieldIterator<FProperty> Property(Source->GetClass()); Property; ++Property)
			{
				if (Property->HasAnyPropertyFlags(CPF_Config))
				{
					Property->CopyCompleteValue_InContainer(Destination, Source);
				}
			}
		}

		bool Finish()
		{
			if (Screen.IsValid())
			{
				Screen->DeactivateWidget();
			}
			if (OriginalSettings.IsValid())
			{
				GEngine->GameUserSettings = OriginalSettings.Get();
				CopyConfig(OriginalSettings->GetClass()->GetDefaultObject(), SavedDefaults.Get());
				OriginalSettings->ApplyNonResolutionSettings();
			}
			if (UArenaLocalPlayer* Player = GetPlayer())
			{
				UGameplayStatics::DeleteGameInSlot(PlayerSlot, Player->GetSharedSettings()->GetPlatformUserIndex());
				UGameplayStatics::DeleteGameInSlot(InputSlot, Player->GetLocalPlayerIndex());
			}
			return true;
		}

		FAutomationTestBase* Test;
		const double Deadline = FPlatformTime::Seconds() + 20.0;
		const FString PlayerSlot = TEXT("ArenaSettingsTest_") + FGuid::NewGuid().ToString();
		const FString InputSlot = PlayerSlot + TEXT("_Input");
		FScopedSettingsIni Ini;
		TStrongObjectPtr<UGameUserSettings> OriginalSettings;
		TStrongObjectPtr<UGameUserSettings> SavedDefaults;
		TWeakObjectPtr<UAudioComponent> Track;
		TWeakObjectPtr<UArenaSettingScreen> Screen;
		TWeakObjectPtr<UGameSettingPanel> Panel;
		TWeakObjectPtr<UGameSettingValueDiscreteDynamic> Output;
		TWeakObjectPtr<UGameSettingValueScalar> Music;
		FString PreviousMixerId;
		FString ResolutionRequest;
		FIntPoint ViewportSize = FIntPoint::ZeroValue;
		float TargetVolume = 0.0f;
		bool bApplied = false;
	};

	class FKeyboardAndDiscard : public IAutomationLatentCommand
	{
	public:
		explicit FKeyboardAndDiscard(FAutomationTestBase* InTest) : Test(InTest) {}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				Test->AddError(FString::Printf(TEXT("Timed out during settings input step %d"), static_cast<int32>(Step)));
				return Close();
			}

			UArenaLocalPlayer* Player = GetPlayer();
			UPrimaryGameLayout* Layout = UPrimaryGameLayout::GetPrimaryGameLayout(Player);
			UCommonUIActionRouterBase* Router = ULocalPlayer::GetSubsystem<UCommonUIActionRouterBase>(Player);
			if (!Layout || !Router)
			{
				return false;
			}

			UCommonActivatableWidget* Leaf = Router->GetLeafmostActivatableWidget();
			if (Step == EStep::Open)
			{
				Screen = PushSettings(Layout);
				if (!Test->TestNotNull(TEXT("Settings on the menu layer"), Screen.Get()))
				{
					return true;
				}
				Step = EStep::SelectKeyboard;
				return false;
			}

			if (Step == EStep::SelectKeyboard && Leaf == Screen.Get())
			{
				Panel = SelectTab(Screen.Get(), TEXT("MouseAndKeyboardCollection"));
				if (!Test->TestNotNull(TEXT("Keyboard tab opens"), Panel.Get()))
				{
					return Close();
				}
				Panel->SelectSetting(TEXT("KBM_Input_Jump"));
				Step = EStep::Capture;
			}
			else if ((Step == EStep::Capture || Step == EStep::Retry) && Leaf == Screen.Get())
			{
				UArenaSettingKeyboardInput* Binding = Cast<UArenaSettingKeyboardInput>(Panel->GetSelectedSetting());
				UListView* List = Cast<UListView>(Panel->GetWidgetFromName(TEXT("ListView_Settings")));
				UUserWidget* Row = List && Binding ? List->GetEntryWidgetFromItem(Binding) : nullptr;
				if (!Row || Binding->GetDevName() != TEXT("KBM_Input_Jump"))
				{
					return false;
				}

				if (Step == EStep::Capture)
				{
					Jump = Binding;
					Original = Binding->GetKey(1);
					for (const FKey& Key : { EKeys::W, EKeys::S, EKeys::Up })
					{
						if (Key != Original && Key != Binding->GetKey(0))
						{
							Conflict = Key;
							break;
						}
					}
				}
				else
				{
					Test->TestEqual(TEXT("A different key cancels sharing"), Binding->GetKey(1), Original);
				}
				if (!Click(Row->GetWidgetFromName(TEXT("Button_SecondaryKey"))))
				{
					return Close();
				}
				Step = EStep::PressConflict;
			}
			else if (Step == EStep::PressConflict && Leaf && Leaf->IsA<UGameSettingPressAnyKey>() && !Leaf->IsA<UKeyAlreadyBoundWarning>())
			{
				PressKey(Conflict);
				Step = EStep::Warning;
			}
			else if (Step == EStep::Warning && Leaf && Leaf->IsA<UKeyAlreadyBoundWarning>())
			{
				Test->TestEqual(TEXT("The first press only shows the conflict warning"), Jump->GetKey(1), Original);
				PressKey(bRetried ? Conflict : EKeys::K);
				Step = bRetried ? EStep::Back : EStep::Retry;
				bRetried = true;
			}
			else if ((Step == EStep::Back || Step == EStep::BackAgain) && Leaf == Screen.Get())
			{
				Test->TestEqual(TEXT("The shared key remains staged until discarded"), Jump->GetKey(1), Conflict);
				PressKey(EKeys::Escape);
				Step = Step == EStep::Back ? EStep::Keep : EStep::Discard;
			}
			else if ((Step == EStep::Keep || Step == EStep::Discard) && Leaf && Leaf->IsA<UCommonGameDialog>())
			{
				UDynamicEntryBox* Box = Cast<UDynamicEntryBox>(Leaf->GetWidgetFromName(TEXT("EntryBox_Buttons")));
				if (!Test->TestTrue(TEXT("Discard and keep-editing buttons"), Box && Box->GetAllEntries().Num() == 2))
				{
					return Close();
				}
				Test->TestTrue(TEXT("Keep editing is the safe default"), Leaf->GetDesiredFocusTarget() == Box->GetAllEntries()[1]);
				if (!Click(Box->GetAllEntries()[Step == EStep::Keep ? 1 : 0]))
				{
					return Close();
				}
				Step = Step == EStep::Keep ? EStep::BackAgain : EStep::Done;
			}
			else if (Step == EStep::Done && (!Screen.IsValid() || !Screen->IsActivated()))
			{
				Test->TestTrue(TEXT("Discard restores the previous key"), Jump.IsValid() && Jump->GetKey(1) == Original);
				return true;
			}
			return false;
		}

	private:
		enum class EStep { Open, SelectKeyboard, Capture, PressConflict, Warning, Retry, Back, Keep, BackAgain, Discard, Done };

		bool Click(UWidget* Widget) const
		{
			UCommonButtonBase* Button = Cast<UCommonButtonBase>(Widget);
			if (!Test->TestNotNull(TEXT("CommonUI button"), Button))
			{
				return false;
			}
			Button->ProcessEvent(Button->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
			return true;
		}

		bool Close()
		{
			if (Screen.IsValid() && Screen->IsActivated())
			{
				Screen->DeactivateWidget();
			}
			return true;
		}

		FAutomationTestBase* Test;
		const double Deadline = FPlatformTime::Seconds() + 20.0;
		EStep Step = EStep::Open;
		TWeakObjectPtr<UArenaSettingScreen> Screen;
		TWeakObjectPtr<UGameSettingPanel> Panel;
		TWeakObjectPtr<UArenaSettingKeyboardInput> Jump;
		FKey Original;
		FKey Conflict;
		bool bRetried = false;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsAudioApplyTest, "Arena.UI.Settings.AudioApply",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsAudioApplyTest::RunTest(const FString& Parameters)
{
	AddExpectedMessagePlain(TEXT("SwapAudioOutputDevice: 'ArenaSettings.MissingDevice'"), ELogVerbosity::Warning, EAutomationExpectedMessageFlags::Contains, 1);
	ADD_LATENT_AUTOMATION_COMMAND(ArenaSettingsClientTests::FAudioApply(this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsKeyboardModalTest, "Arena.UI.Settings.KeyboardAndDiscard",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsKeyboardModalTest::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(ArenaSettingsClientTests::FKeyboardAndDiscard(this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsLanguageStartupTest, "Arena.UI.Settings.LanguageStartup",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsLanguageStartupTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsClientTests;
	UArenaLocalPlayer* Player = GetPlayer();
	const FIntProperty* Version = FindFProperty<FIntProperty>(ULocalPlayerSaveGame::StaticClass(), TEXT("SavedDataVersion"));
	if (!TestTrue(TEXT("Standalone primary player and versioned save"), Player && Player->IsPrimaryPlayer() && Version && !GIsEditor))
	{
		return false;
	}

	FScopedSettingsIni Ini;
	GConfig->SetString(TEXT("Internationalization"), TEXT("Culture"), TEXT("zh-Hans"), GGameUserSettingsIni);
	FInternationalization& Internationalization = FInternationalization::Get();
	FInternationalization::FCultureStateSnapshot Original;
	Internationalization.BackupCultureState(Original);
	const FString CommandLine = FCommandLine::Get();
	ON_SCOPE_EXIT
	{
		FCommandLine::Set(*CommandLine);
		Internationalization.RestoreCultureState(Original);
	};

	// Keep the runtime language different from the legacy setting so overriding it is observable.
	for (const TCHAR* Arguments : { TEXT("-LANGUAGE=en"), TEXT("-CULTURE=en"), TEXT("") })
	{
		FCommandLine::Set(Arguments);
		Internationalization.SetCurrentLanguage(TEXT("en"));
		UArenaSettingsShared* Settings = NewObject<UArenaSettingsShared>();
		Version->SetPropertyValue_InContainer(Settings, 1);
		Settings->InitializeSaveGame(Player, TEXT("LegacySettings"), true);
		Settings->ApplyCultureSettings();
		TestEqual(TEXT("Version one imports the legacy preference"), Settings->GetPreferredLanguage(), FString(TEXT("zh-Hans")));
		TestEqual(FString::Printf(TEXT("Runtime language with '%s'"), Arguments),
			Internationalization.GetCurrentLanguage()->GetName(), FString(*Arguments ? TEXT("en") : TEXT("zh-Hans")));
		TestEqual(TEXT("Changing language preserves the locale"), Internationalization.GetCurrentLocale()->GetName(), Original.Locale);
	}

	UArenaSettingsShared* Current = NewObject<UArenaSettingsShared>();
	Version->SetPropertyValue_InContainer(Current, 2);
	Current->InitializeSaveGame(Player, TEXT("CurrentSettings"), true);
	Current->ApplyCultureSettings();
	TestTrue(TEXT("Version two can follow the system despite a stale legacy entry"), Current->GetPreferredLanguage().IsEmpty());

	Internationalization.SetCurrentLanguage(TEXT("zh-Hans"));
	Current->SetPendingCulture(TEXT("zh-Hans"));
	Internationalization.SetCurrentLanguage(TEXT("en"));
	Current->ApplyCultureSettings();
	TestEqual(TEXT("Apply commits the draft after an external language change"), Current->GetPreferredLanguage(), FString(TEXT("zh-Hans")));
	TestEqual(TEXT("The selected language takes effect"), Internationalization.GetCurrentLanguage()->GetName(), FString(TEXT("zh-Hans")));
	FString Legacy;
	TestFalse(TEXT("A player choice retires the legacy key"), GConfig->GetString(TEXT("Internationalization"), TEXT("Culture"), Legacy, GGameUserSettingsIni));

	Current->ResetToDefaultCulture();
	Internationalization.SetCurrentLanguage(TEXT("en"));
	TestTrue(TEXT("An external change also preserves a pending reset"), Current->ShouldResetToDefaultCulture());
	Current->ApplyCultureSettings();
	TestTrue(TEXT("Apply commits the system default"), Current->GetPreferredLanguage().IsEmpty());
	TestFalse(TEXT("Apply consumes the reset request"), Current->ShouldResetToDefaultCulture());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsLanguageProfileIsolationTest, "Arena.UI.Settings.LanguageProfileIsolation",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsLanguageProfileIsolationTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsClientTests;
	UArenaLocalPlayer* Player = GetPlayer();
	if (!TestNotNull(TEXT("Standalone local player"), Player))
	{
		return false;
	}

	// Use a second temporary file so even a failed restoration cannot affect the user's settings.
	FScopedSettingsIni CallerIni;
	FCommandLine::Append(TEXT(" \"quoted argument\" -LANGUAGE=en -Culture=\"zh-Hans\" -ArenaMarker=\"two words\""));
	const FString CommandLine = FCommandLine::Get();
	FInternationalization& Internationalization = FInternationalization::Get();
	const TCHAR* Cultures[] = { TEXT("zh-Hans"), TEXT(""), nullptr };
	for (const TCHAR* Culture : Cultures)
	{
		if (Culture)
		{
			GConfig->SetString(TEXT("Internationalization"), TEXT("Culture"), Culture, CallerIni.Filename);
		}
		else
		{
			GConfig->RemoveKey(TEXT("Internationalization"), TEXT("Culture"), CallerIni.Filename);
		}

		bool bRestoredBeforeNotification = false;
		FDelegateHandle Handle;
		{
			FScopedLanguageProfile Profile(Player);
			TestTrue(TEXT("The test profile ignores language overrides"), Player->GetSharedSettings()->ShouldChooseLanguageOnStartup());
			TestTrue(TEXT("Quoted arguments remain separate after filtering"),
				FString(FCommandLine::Get()).Contains(TEXT(" -ArenaMarker=\"two words\"")));
			const FString ProfileIni = GGameUserSettingsIni;
			TestNotEqual(TEXT("The profile uses a separate ini"), ProfileIni, CallerIni.Filename);
			UGameUserSettings::LoadConfigIni();
			TestEqual(TEXT("Reloading settings keeps the temporary ini"), GGameUserSettingsIni, ProfileIni);

			// Simulate a write through a cached path so the snapshot must restore the original key.
			GConfig->SetString(TEXT("Internationalization"), TEXT("Culture"), TEXT("en"), CallerIni.Filename);
			Internationalization.SetCurrentLanguage(Profile.OriginalCulture.Language == TEXT("en") ? TEXT("zh-Hans") : TEXT("en"));
			Handle = Internationalization.OnCultureChanged().AddLambda([&]()
			{
				FString Value;
				const bool bHasValue = GConfig->GetString(TEXT("Internationalization"), TEXT("Culture"), Value, GGameUserSettingsIni);
				bRestoredBeforeNotification = CommandLine.Equals(FCommandLine::Get()) && GGameUserSettingsIni == CallerIni.Filename
					&& (Culture ? bHasValue && Value.Equals(Culture) : !bHasValue);
			});
		}
		Internationalization.OnCultureChanged().Remove(Handle);

		TestTrue(TEXT("Culture listeners see the original command line and language configuration"), bRestoredBeforeNotification);
		TestTrue(TEXT("The complete command line is restored"), CommandLine.Equals(FCommandLine::Get()));
		TestEqual(TEXT("The caller's ini path is restored"), GGameUserSettingsIni, CallerIni.Filename);
		FString Restored;
		const bool bHasOverride = GConfig->GetString(TEXT("Internationalization"), TEXT("Culture"), Restored, GGameUserSettingsIni);
		TestEqual(TEXT("The legacy key retains its presence"), bHasOverride, Culture != nullptr);
		if (Culture)
		{
			TestEqual(TEXT("The legacy value is restored, including an empty override"), Restored, FString(Culture));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsFirstLanguageTest, "Arena.UI.Settings.FirstLanguageChoice",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsFirstLanguageTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsClientTests;
	UArenaLocalPlayer* Player = GetPlayer();
	UClass* StartupClass = LoadClass<UArenaStartupWidget>(nullptr, TEXT("/Game/UI/Menu/W_ArenaStartup.W_ArenaStartup_C"));
	if (!TestTrue(TEXT("Standalone player, shared settings and startup blueprint"), Player && Player->IsPrimaryPlayer() && StartupClass))
	{
		return false;
	}

	FScopedLanguageProfile Profile(Player);
	FInternationalization& Internationalization = FInternationalization::Get();
	UArenaSettingsShared* NewProfile = Player->GetSharedSettings();
	NewProfile->ApplyCultureSettings();
	Internationalization.SetCurrentLanguage(TEXT("en"));

	UArenaStartupWidget* Screen = CreateWidget<UArenaStartupWidget>(Player->GetPlayerController(Player->GetWorld()), StartupClass);
	if (!TestNotNull(TEXT("First launch welcome screen"), Screen))
	{
		return false;
	}
	const TSharedRef<SWidget> Slate = Screen->TakeWidget();
	Screen->ActivateWidget();
	ON_SCOPE_EXIT
	{
		Screen->DeactivateWidget();
	};

	TestEqual(TEXT("A new player sees the welcome prompt first"), Screen->GetStartupSnapshot().State, EArenaStartupState::WaitingForInput);
	TestEqual(TEXT("The initial prompt asks for a key"), Screen->GetStartupSnapshot().HeadlineText.ToString(), FString(TEXT("PRESS ANY KEY TO START")));
	UPrimaryGameLayout* Layout = UPrimaryGameLayout::GetPrimaryGameLayout(Player);
	UCommonActivatableWidgetContainerBase* Modal = Layout ? Layout->GetLayerWidget(FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Modal"))) : nullptr;
	if (!TestTrue(TEXT("No modal before the first input"), Modal && !Modal->GetActiveWidget()))
	{
		return false;
	}

	Screen->RequestStartGame();
	UArenaConfirmationScreen* Dialog = Cast<UArenaConfirmationScreen>(Modal->GetActiveWidget());
	if (!TestNotNull(TEXT("The welcome action opens a language dialog"), Dialog))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		if (Modal->GetActiveWidget() == Dialog)
		{
			Dialog->DeactivateWidget();
		}
	};
	Screen->RequestStartGame();
	Screen->RequestContinueOffline();
	TestEqual(TEXT("Login actions cannot skip selection"), Screen->GetStartupSnapshot().State, EArenaStartupState::ChoosingLanguage);
	TestTrue(TEXT("A second start request does not duplicate the picker"), Modal->GetActiveWidget() == Dialog);

	UWidgetSwitcher* Body = Cast<UWidgetSwitcher>(Dialog->GetWidgetFromName(TEXT("DialogContent")));
	UCommonRotator* Choice = Cast<UCommonRotator>(Dialog->GetWidgetFromName(TEXT("ChoiceRotator")));
	UCommonButtonBase* Next = Cast<UCommonButtonBase>(Dialog->GetWidgetFromName(TEXT("NextChoice")));
	UDynamicEntryBox* Actions = Cast<UDynamicEntryBox>(Dialog->GetWidgetFromName(TEXT("EntryBox_Buttons")));
	if (!TestTrue(TEXT("One selector and one confirmation action"), Body && Body->GetActiveWidgetIndex() == 1
		&& Choice && Next && Actions && Actions->GetAllEntries().Num() == 1))
	{
		return false;
	}

	const UArenaSettingValueDiscrete_Language* LanguageSetting = GetDefault<UArenaSettingValueDiscrete_Language>();
	const int32 InitialIndex = LanguageSetting->GetDiscreteOptionDefaultIndex();
	TestEqual(TEXT("Preselect the supported system language"), Choice->GetSelectedIndex(), InitialIndex);
	const TArray<FText> Names = LanguageSetting->GetDiscreteOptions();
	for (int32 Index = 0; Index < Names.Num(); ++Index)
	{
		TestEqual(TEXT("Each option uses its own language name"), Choice->GetSelectedText().ToString(),
			Names[(InitialIndex + Index) % Names.Num()].ToString());
		Next->ProcessEvent(Next->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
	}
	TestEqual(TEXT("The selector wraps around"), Choice->GetSelectedIndex(), InitialIndex);
	if (Choice->GetSelectedText().ToString() != TEXT("简体中文"))
	{
		Next->ProcessEvent(Next->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
	}
	TestEqual(TEXT("The Chinese option is readable in English"), Choice->GetSelectedText().ToString(), FString(TEXT("简体中文")));
	TestTrue(TEXT("Cycling does not save a preference"), NewProfile->GetPreferredLanguage().IsEmpty());
	TestEqual(TEXT("Cycling does not apply the draft"), Internationalization.GetCurrentLanguage()->GetName(), FString(TEXT("en")));

	UUserWidget* Confirm = Actions->GetAllEntries()[0];
	Confirm->ProcessEvent(Confirm->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
	TestNull(TEXT("Selection closes the modal"), Modal->GetActiveWidget());
	TestNotEqual(TEXT("Selection does not repeat the welcome prompt"), Screen->GetStartupSnapshot().State, EArenaStartupState::WaitingForInput);
	TestNotEqual(TEXT("Selection continues to login"), Screen->GetStartupSnapshot().State, EArenaStartupState::ChoosingLanguage);
	TestEqual(TEXT("The game language changes immediately"), Internationalization.GetCurrentLanguage()->GetName(), FString(TEXT("zh-Hans")));
	TestEqual(TEXT("The locale is independent of language"), Internationalization.GetCurrentLocale()->GetName(), Profile.OriginalCulture.Locale);
	TestTrue(TEXT("First selection was saved before login"), NewProfile->WasLastSaveSuccessful());

	Screen->DeactivateWidget();
	Internationalization.SetCurrentLanguage(TEXT("en"));
	UArenaSettingsShared* Reloaded = Profile.Reload();
	Reloaded->ApplyCultureSettings();
	Screen->ActivateWidget();
	TestEqual(TEXT("The saved language was loaded"), Reloaded->GetPreferredLanguage(), FString(TEXT("zh-Hans")));
	TestEqual(TEXT("A returning player still sees the welcome screen"), Screen->GetStartupSnapshot().State, EArenaStartupState::WaitingForInput);
	TestFalse(TEXT("A returning player skips the picker on start"), Reloaded->ShouldChooseLanguageOnStartup());

	UTextBlock* Headline = Cast<UTextBlock>(Screen->GetWidgetFromName(TEXT("HeadlineText")));
	if (!TestNotNull(TEXT("Bound startup headline"), Headline))
	{
		return false;
	}
	TestEqual(TEXT("Reloaded Chinese label"), Headline->GetText().ToString(), FString(TEXT("按任意键开始")));
	UClass* TopBarClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/UI/Hud/TopBar/WBP_ArenaTopBar.WBP_ArenaTopBar_C"));
	UUserWidget* TopBar = TopBarClass ? CreateWidget<UUserWidget>(Player->GetPlayerController(Player->GetWorld()), TopBarClass) : nullptr;
	UTextBlock* Clock = TopBar ? Cast<UTextBlock>(TopBar->GetWidgetFromName(TEXT("ClockLabel"))) : nullptr;
	if (!TestNotNull(TEXT("Match HUD clock label"), Clock))
	{
		return false;
	}
	const TSharedRef<SWidget> HudSlate = TopBar->TakeWidget();
	TestEqual(TEXT("HUD uses the selected language"), Clock->GetText().ToString(), FString(TEXT("剩余时间")));

	UClass* SettingsClass = LoadClass<UArenaSettingScreen>(nullptr, TEXT("/Game/UI/Settings/W_ArenaSettingScreen.W_ArenaSettingScreen_C"));
	UArenaSettingScreen* Menu = SettingsClass ? CreateWidget<UArenaSettingScreen>(Player->GetPlayerController(Player->GetWorld()), SettingsClass) : nullptr;
	if (!TestNotNull(TEXT("Settings screen"), Menu))
	{
		return false;
	}

	const TSharedRef<SWidget> MenuSlate = Menu->TakeWidget();
	Menu->ActivateWidget();
	ON_SCOPE_EXIT
	{
		Menu->DeactivateWidget();
	};

	const FObjectProperty* Property = FindFProperty<FObjectProperty>(UGameSettingScreen::StaticClass(), TEXT("Registry"));
	UGameSettingRegistry* Registry = Property ? Cast<UGameSettingRegistry>(Property->GetObjectPropertyValue_InContainer(Menu)) : nullptr;
	UGameSettingValueDiscrete* Language = Registry ? Cast<UGameSettingValueDiscrete>(Registry->FindSettingByDevName(TEXT("Language"))) : nullptr;
	if (!TestNotNull(TEXT("Game language setting"), Language))
	{
		return false;
	}
	TestEqual(TEXT("Setting name is localized"), Language->GetDisplayName().ToString(), FString(TEXT("游戏语言")));
	TestEqual(TEXT("Settings reflect the saved language"), Language->GetDiscreteOptionIndex(), 1);
	Language->SetDiscreteOptionByIndex(0);
	TestTrue(TEXT("Changing language creates a draft"), Language->HasChangedFromInitial());
	Language->RestoreToInitial();
	TestFalse(TEXT("Undo discards the language draft"), Language->HasChangedFromInitial());
	Language->SetDiscreteOptionByIndex(0);
	TestEqual(TEXT("A draft does not switch language"), Headline->GetText().ToString(), FString(TEXT("按任意键开始")));
	Reloaded->ApplyCultureSettings();
	TestEqual(TEXT("Apply commits the selection"), Reloaded->GetPreferredLanguage(), FString(TEXT("en")));
	TestEqual(TEXT("The setting switches back to English"), Language->GetDisplayName().ToString(), FString(TEXT("Game Language")));
	TestEqual(TEXT("The existing HUD switches back to English"), Clock->GetText().ToString(), FString(TEXT("MATCH TIME")));
	TestEqual(TEXT("The existing widget switches back to English"), Headline->GetText().ToString(), FString(TEXT("PRESS ANY KEY TO START")));
	return true;
}

#endif
