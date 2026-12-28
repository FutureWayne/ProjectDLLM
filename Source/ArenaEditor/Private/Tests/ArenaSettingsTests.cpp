// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Audio/ArenaAudioSettings.h"
#include "Components/ListView.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StreamableManager.h"
#include "Engine/World.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "GameFramework/Pawn.h"
#include "GameSettingRegistry.h"
#include "GameSettingValueDiscrete.h"
#include "GameSettingValueScalar.h"
#include "GameState/ArenaGameState.h"
#include "HAL/IConsoleManager.h"
#include "Input/ArenaGamepadDeadZone.h"
#include "Input/ArenaInputConfig.h"
#include "Input/CommonUIInputSettings.h"
#include "Input/UIActionBinding.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Internationalization/Internationalization.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Internationalization/TextLocalizationResource.h"
#include "Kismet/GameplayStatics.h"
#include "Messaging/CommonMessagingSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "Player/ArenaLocalPlayer.h"
#include "Player/ArenaPlayerController.h"
#include "PrimaryGameLayout.h"
#include "Settings/ArenaSettingsLocal.h"
#include "Settings/ArenaSettingsShared.h"
#include "Settings/CustomSettings/ArenaSettingKeyboardInput.h"
#include "Sound/AudioSettings.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundEffectSubmix.h"
#include "Sound/SoundSubmix.h"
#include "SoundControlBus.h"
#include "SoundControlBusMix.h"
#include "UI/ArenaHUDLayout.h"
#include "UI/ArenaSettingScreen.h"
#include "UI/Widget/ArenaPerformanceReadout.h"
#include "Widgets/GameSettingListEntry.h"
#include "Widgets/GameSettingPanel.h"

namespace ArenaSettingsTests
{
	struct FSettingsContext
	{
		UGameInstance* Instance = nullptr;
		UWorld* World = nullptr;
		UArenaLocalPlayer* Player = nullptr;
		AArenaPlayerController* Controller = nullptr;
		UArenaSettingScreen* Screen = nullptr;
		UGameSettingRegistry* Registry = nullptr;
		TSharedPtr<SWidget> Slate;

		bool Initialize()
		{
			Instance = NewObject<UGameInstance>(GEngine);
			Instance->InitializeStandalone();
			World = Instance->GetWorld();

			UClass* ControllerClass = LoadClass<AArenaPlayerController>(nullptr,
				TEXT("/Game/Blueprints/PlayerController/B_ArenaPlayerController.B_ArenaPlayerController_C"));
			if (!World || !ControllerClass)
			{
				return false;
			}

			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();

			UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
			Viewport->Init(*Instance->GetWorldContext(), Instance, false);
			Instance->GetWorldContext()->GameViewport = Viewport;

			Controller = World->SpawnActor<AArenaPlayerController>(ControllerClass);
			Player = NewObject<UArenaLocalPlayer>(GEngine);
			Instance->AddLocalPlayer(Player, FPlatformUserId::CreateFromInternalId(0));
			Controller->SetPlayer(Player);
			return FLocalPlayerContext(Player, World).IsValid() && Controller->PlayerInput != nullptr;
		}

		bool OpenSettings()
		{
			UClass* ScreenClass = LoadClass<UArenaSettingScreen>(nullptr,
				TEXT("/Game/UI/Settings/W_ArenaSettingScreen.W_ArenaSettingScreen_C"));
			if (!ScreenClass)
			{
				return false;
			}

			Screen = CreateWidget<UArenaSettingScreen>(Controller, ScreenClass);
			if (!Screen)
			{
				return false;
			}

			Slate = Screen->TakeWidget();
			Screen->ActivateWidget();
			const FObjectProperty* Property = FindFProperty<FObjectProperty>(UGameSettingScreen::StaticClass(), TEXT("Registry"));
			Registry = Property ? Cast<UGameSettingRegistry>(Property->GetObjectPropertyValue_InContainer(Screen)) : nullptr;
			return Registry && Screen->IsActivated();
		}

		TSharedPtr<FUIActionBinding> FindAction(FKey Key) const
		{
			for (const FUIActionBindingHandle& Handle : Screen->GetActionBindings())
			{
				const TSharedPtr<FUIActionBinding> Action = FUIActionBinding::FindBinding(Handle);
				if (Action && Action->NormalMappings.ContainsByPredicate([Key](const FUIActionKeyMapping& Mapping)
				{
					return Mapping.Key == Key;
				}))
				{
					return Action;
				}
			}
			return nullptr;
		}

		template <typename T>
		T* Find(FName Name) const
		{
			return Cast<T>(Registry->FindSettingByDevName(Name));
		}

		void Shutdown()
		{
			if (Screen)
			{
				Screen->DeactivateWidget();
				Slate.Reset();
			}
			if (World)
			{
				World->BeginTearingDown();
			}
			if (Instance)
			{
				Instance->Shutdown();
			}
			if (World)
			{
				World->DestroyWorld(false);
				GEngine->DestroyWorldContext(World);
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsMatchPreloadTest, "Arena.UI.Settings.MatchPreload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsMatchPreloadTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsTests;
	const TSharedRef<FSettingsContext> Context = MakeShared<FSettingsContext>();
	if (!TestTrue(TEXT("Local player initialized"), Context->Initialize()))
	{
		Context->Shutdown();
		return false;
	}

	UClass* HUDClass = LoadClass<UArenaHUDLayout>(nullptr, TEXT("/Game/UI/Hud/WBP_CharacterOverlay.WBP_CharacterOverlay_C"));
	UArenaHUDLayout* HUD = HUDClass ? CreateWidget<UArenaHUDLayout>(Context->Controller, HUDClass) : nullptr;
	if (!TestNotNull(TEXT("Production match HUD created"), HUD))
	{
		Context->Shutdown();
		return false;
	}

	const FSoftObjectPath SettingsPath(TEXT("/Game/UI/Settings/W_ArenaSettingScreen.W_ArenaSettingScreen_C"));
	TArray<TSharedRef<FStreamableHandle>> ExistingHandles;
	UAssetManager::GetStreamableManager().GetActiveHandles(SettingsPath, ExistingHandles);
	TSharedPtr<SWidget> SlateHUD = HUD->TakeWidget();

	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
		[this, Context, SettingsPath, ExistingHandles = MoveTemp(ExistingHandles), SlateHUD = MoveTemp(SlateHUD),
			Deadline = FPlatformTime::Seconds() + 15.0]() mutable
		{
			TArray<TSharedRef<FStreamableHandle>> Handles;
			UAssetManager::GetStreamableManager().GetActiveHandles(SettingsPath, Handles);
			const TSharedRef<FStreamableHandle>* Preload = Handles.FindByPredicate([&ExistingHandles](const TSharedRef<FStreamableHandle>& Handle)
			{
				return !ExistingHandles.Contains(Handle) && Handle->HasLoadCompleted();
			});
			if (!Preload && FPlatformTime::Seconds() < Deadline)
			{
				return false;
			}

			const UClass* SettingsClass = Preload ? Cast<UClass>((*Preload)->GetLoadedAsset()) : nullptr;
			TestTrue(TEXT("Match HUD preloads the settings class without opening either menu"),
				SettingsClass && SettingsClass->IsChildOf(UArenaSettingScreen::StaticClass()));

			SlateHUD.Reset();
			if (Preload)
			{
				TestFalse(TEXT("Destroying the HUD releases its settings preload"), (*Preload)->IsActive());
			}
			Context->Shutdown();
			return true;
		}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaUILocalizationResourcesTest, "Arena.UI.Localization.Resources",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaUILocalizationResourcesTest::RunTest(const FString& Parameters)
{
	const FString Target = FPaths::ProjectContentDir() / TEXT("Localization/ArenaSettings");
	FTextLocalizationResource English;
	FTextLocalizationResource Chinese;
	if (!TestTrue(TEXT("Compiled English UI resources load"), English.LoadFromFile(Target / TEXT("en/ArenaSettings.locres"), 0))
		|| !TestTrue(TEXT("Compiled Chinese UI resources load"), Chinese.LoadFromFile(Target / TEXT("zh-Hans/ArenaSettings.locres"), 0)))
	{
		return false;
	}

	TestFalse(TEXT("English UI resources contain text"), English.Entries.IsEmpty());
	TestEqual(TEXT("Both languages cover the same number of keys"), Chinese.Entries.Num(), English.Entries.Num());
	for (const auto& Pair : English.Entries)
	{
		const FTextLocalizationResource::FEntry* Translation = Chinese.Entries.Find(Pair.Key);
		const FString Id = Pair.Key.GetNamespace().ToString() + TEXT("/") + Pair.Key.GetKey().ToString();
		if (!Translation || Translation->SourceStringHash != Pair.Value.SourceStringHash)
		{
			AddError(FString::Printf(TEXT("Missing or stale localized UI text for %s"), *Id));
			continue;
		}
		const FString* Source = Pair.Value.LocalizedString.Get();
		const FString* Localized = Translation->LocalizedString.Get();
		if (!Source || !Localized || Source->IsEmpty() || Localized->IsEmpty())
		{
			AddError(FString::Printf(TEXT("Empty UI text for %s"), *Id));
			continue;
		}

		// A valid format pattern can still drop an argument required by the widget.
		if (Source->Contains(TEXT("{")) || Localized->Contains(TEXT("{")))
		{
			TArray<FString> SourceArguments;
			TArray<FString> LocalizedArguments;
			FTextFormat::FromString(*Source).GetFormatArgumentNames(SourceArguments);
			FTextFormat::FromString(*Localized).GetFormatArgumentNames(LocalizedArguments);
			SourceArguments.Sort();
			LocalizedArguments.Sort();
			if (SourceArguments != LocalizedArguments)
			{
				AddError(FString::Printf(TEXT("Format arguments differ between languages for %s"), *Id));
			}
		}
	}
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsScreenTest, "Arena.UI.Settings.ScreenAndUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsScreenTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsTests;
	FSettingsContext Context;
	const bool bInitialSubtitles = UGameplayStatics::AreSubtitlesEnabled();
	ON_SCOPE_EXIT
	{
		Context.Shutdown();
		UGameplayStatics::SetSubtitlesEnabled(bInitialSubtitles);
	};

	if (!TestTrue(TEXT("Production settings screen activates"), Context.Initialize() && Context.OpenSettings()))
	{
		return false;
	}

	TestNotNull(TEXT("List and details panel"), Cast<UGameSettingPanel>(Context.Screen->GetWidgetFromName(TEXT("Settings_Panel"))));
	TestNotNull(TEXT("Tab list"), Context.Screen->GetWidgetFromName(TEXT("TopSettingsTabs")));
	TestNotNull(TEXT("Actions"), Context.Screen->GetWidgetFromName(TEXT("BottomActionBar")));
	TestTrue(TEXT("Reset is available on a clean page"), Context.FindAction(EKeys::R).IsValid());
	TestFalse(TEXT("Clean screen hides Apply"), Context.FindAction(EKeys::F).IsValid());
	TestFalse(TEXT("Clean screen hides Undo"), Context.FindAction(EKeys::Z).IsValid());

	UGameSettingValueDiscrete* Quality = Context.Find<UGameSettingValueDiscrete>(TEXT("GraphicsQualityPresets"));
	UGameSettingValueDiscrete* Mode = Context.Find<UGameSettingValueDiscrete>(TEXT("WindowMode"));
	UGameSettingValueScalar* Volume = Context.Find<UGameSettingValueScalar>(TEXT("MusicVolume"));
	UGameSettingValueDiscrete* Subtitles = Context.Find<UGameSettingValueDiscrete>(TEXT("Subtitles"));
	UGameSettingValueScalar* Sensitivity = Context.Find<UGameSettingValueScalar>(TEXT("MouseSensitivityYaw"));
	UGameSettingValueDiscrete* Invert = Context.Find<UGameSettingValueDiscrete>(TEXT("InvertVerticalAxis_Gamepad"));
	UGameSettingValueDiscrete* FrameTime = Context.Find<UGameSettingValueDiscrete>(TEXT("PerfStat_3"));
	if (!TestTrue(TEXT("All five tabs and the statistics subpage are registered"),
		Quality && Mode && Volume && Subtitles && Sensitivity && Invert && FrameTime))
	{
		return false;
	}

	// A round trip to the original value must remove the footer actions without using Undo.
	const int32 InitialCaptions = Subtitles->GetDiscreteOptionIndex();
	Subtitles->SetDiscreteOptionByIndex(1 - InitialCaptions);
	TestTrue(TEXT("A changed option enables Apply"), Context.FindAction(EKeys::F).IsValid());
	TestEqual(TEXT("Subtitles reach the engine"), UGameplayStatics::AreSubtitlesEnabled(), InitialCaptions == 0);
	Subtitles->SetDiscreteOptionByIndex(InitialCaptions);
	TestFalse(TEXT("Manual revert clears pending changes"), Context.FindAction(EKeys::Z).IsValid());

	UGameUserSettings* Local = GEngine->GetGameUserSettings();
	const Scalability::FQualityLevels InitialQuality = Local->ScalabilityQuality;
	const FIntPoint InitialResolution = Local->GetScreenResolution();
	const EWindowMode::Type InitialMode = Local->GetFullscreenMode();
	const double InitialVolume = Volume->GetValue();
	const double InitialSensitivity = Sensitivity->GetValue();
	const int32 InitialInversion = Invert->GetDiscreteOptionIndex();
	const bool bMouseInversion = Context.Player->GetSharedSettings()->GetInvertVerticalAxis();
	const int32 InitialMetric = FrameTime->GetDiscreteOptionIndex();

	Mode->SetDiscreteOptionByIndex(Mode->GetDiscreteOptionIndex() == 0 ? 1 : 0);
	Quality->SetDiscreteOptionByIndex(Quality->GetDiscreteOptionIndex() == 0 ? 1 : 0);
	Volume->SetValue(0.35);
	Volume->ResetToDefault();
	TestEqual(TEXT("Reset uses the project music default"), Volume->GetValue(), 1.0);
	Sensitivity->SetValue(InitialSensitivity > 1.0 ? 0.8 : 1.6);
	Invert->SetDiscreteOptionByIndex(1 - InitialInversion);
	FrameTime->SetDiscreteOptionByIndex(InitialMetric == 0 ? 3 : 0);
	TestTrue(TEXT("The staged preset affects graphics"), Local->ScalabilityQuality != InitialQuality);
	TestEqual(TEXT("Gamepad inversion leaves the mouse unchanged"), Context.Player->GetSharedSettings()->GetInvertVerticalAxis(), bMouseInversion);
	TestTrue(TEXT("Gamepad Apply action"), Context.FindAction(EKeys::Gamepad_FaceButton_Top).IsValid());

	TSharedPtr<FUIActionBinding> Undo = Context.FindAction(EKeys::Z);
	if (!TestTrue(TEXT("Changes enable Undo"), Undo.IsValid()))
	{
		return false;
	}

	Undo->OnExecuteAction.ExecuteIfBound();
	TestFalse(TEXT("Undo clears Apply"), Context.FindAction(EKeys::F).IsValid());
	TestTrue(TEXT("Undo restores even unlisted scalability channels"), Local->ScalabilityQuality == InitialQuality);
	TestTrue(TEXT("Undo restores the prior window mode"), Local->GetFullscreenMode() == InitialMode);
	TestEqual(TEXT("Undo restores the exact resolution"), Local->GetScreenResolution(), InitialResolution);
	TestEqual(TEXT("Undo restores the saved volume"), Volume->GetValue(), InitialVolume);
	TestEqual(TEXT("Undo restores the mouse sensitivity"), Sensitivity->GetValue(), InitialSensitivity);
	TestEqual(TEXT("Undo restores the controller inversion"), Invert->GetDiscreteOptionIndex(), InitialInversion);
	TestEqual(TEXT("Undo restores the statistics mode"), FrameTime->GetDiscreteOptionIndex(), InitialMetric);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsListRowGenerationTest, "Arena.UI.Settings.ListRowGeneration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsListRowGenerationTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsTests;
	FSettingsContext Context;
	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};
	if (!TestTrue(TEXT("Settings screen activates"), Context.Initialize() && Context.OpenSettings()))
	{
		return false;
	}

	UGameSettingPanel* Panel = Cast<UGameSettingPanel>(Context.Screen->GetWidgetFromName(TEXT("Settings_Panel")));
	UListView* List = Panel ? Cast<UListView>(Panel->GetWidgetFromName(TEXT("ListView_Settings"))) : nullptr;
	UGameSetting* WindowMode = Context.Find<UGameSetting>(TEXT("WindowMode"));
	UGameSetting* Resolution = Context.Find<UGameSetting>(TEXT("Resolution"));
	if (!TestTrue(TEXT("Production list and both display settings exist"), List && WindowMode && Resolution))
	{
		return false;
	}

	FGameSettingFilterState Filter;
	Filter.AddSettingToRootList(WindowMode);
	Filter.AddSettingToRootList(Resolution);
	Panel->SetFilterState(Filter);
	const TSharedRef<SWidget> SlateList = List->TakeWidget();
	ON_SCOPE_EXIT
	{
		// Clearing the selection cancels pending detail extensions before the test world is destroyed.
		List->ClearSelection();
	};
	FTSTicker::GetCoreTicker().Tick(0.016f);
	List->CancelScrollIntoView();

	const auto TickList = [&SlateList](double Height)
	{
		SlateList->SlatePrepass();
		SlateList->Tick(FGeometry::MakeRoot(FVector2D(900.0, Height), FSlateLayoutTransform()), FPlatformTime::Seconds(), 0.016f);
	};
	TickList(1.0);
	if (!TestNotNull(TEXT("The first row is generated"), List->GetEntryWidgetFromItem(WindowMode))
		|| !TestNull(TEXT("The second row is not yet generated"), List->GetEntryWidgetFromItem(Resolution)))
	{
		return false;
	}

	List->SetSelectedItem(Resolution);
	if (!TestFalse(TEXT("No item refresh is pending before resizing"), List->IsRefreshPending()))
	{
		return false;
	}

	TickList(600.0);
	const UGameSettingListEntrySetting_Discrete* Row = List->GetEntryWidgetFromItem<UGameSettingListEntrySetting_Discrete>(Resolution);
	if (!TestNotNull(TEXT("Resizing generates the preselected discrete row"), Row))
	{
		return false;
	}

	TestTrue(TEXT("The new row represents the selected setting"), Row->IsListItemSelected());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsBackFallbackTest, "Arena.UI.Settings.BackWithoutDialog",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsBackFallbackTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsTests;
	FSettingsContext Context;
	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	if (!TestTrue(TEXT("Settings activate without a root layout"), Context.Initialize() && Context.OpenSettings()))
	{
		return false;
	}

	TestNotNull(TEXT("Messaging subsystem exists"), Context.Player->GetSubsystem<UCommonMessagingSubsystem>());
	TestNull(TEXT("The modal layer cannot be reached"), UPrimaryGameLayout::GetPrimaryGameLayout(Context.Player));
	UGameSettingValueScalar* Volume = Context.Find<UGameSettingValueScalar>(TEXT("MusicVolume"));
	if (!TestNotNull(TEXT("Music volume"), Volume))
	{
		return false;
	}

	const double InitialVolume = Volume->GetValue();
	ON_SCOPE_EXIT
	{
		Volume->SetValue(InitialVolume);
	};
	for (const bool bDetached : { false, true })
	{
		Context.Screen->ActivateWidget();
		Volume->SetValue(InitialVolume > 0.5 ? 0.2 : 0.8);
		TSharedPtr<FUIActionBinding> Back = Context.FindAction(EKeys::Escape);
		if (!TestTrue(TEXT("Back is bound on a dirty screen"), Back && Context.FindAction(EKeys::F)))
		{
			return false;
		}

		if (bDetached)
		{
			// A local player that hasn't joined the game instance has no messaging subsystem.
			Context.Screen->SetOwningLocalPlayer(NewObject<UArenaLocalPlayer>(GEngine));
			TestNull(TEXT("No dialog service"), ULocalPlayer::GetSubsystem<UCommonMessagingSubsystem>(Context.Screen->GetOwningLocalPlayer()));
		}
		Back->OnExecuteAction.ExecuteIfBound();
		TestFalse(TEXT("Back can leave settings without a confirmation dialog"), Context.Screen->IsActivated());
		TestEqual(TEXT("Unconfirmed preview is rolled back"), Volume->GetValue(), InitialVolume);
		TestFalse(TEXT("No draft is left on the pooled screen"), Context.FindAction(EKeys::F).IsValid());
		if (bDetached)
		{
			Context.Screen->SetOwningLocalPlayer(Context.Player);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsResolutionTest, "Arena.UI.Settings.ResolutionPreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsResolutionTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsTests;
	FSettingsContext Context;
	UGameUserSettings* Local = GEngine->GetGameUserSettings();
	IConsoleVariable* Percentage = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));
	if (!TestNotNull(TEXT("Game settings"), Local) || !TestNotNull(TEXT("Screen percentage"), Percentage))
	{
		return false;
	}

	const Scalability::FQualityLevels Saved = Local->ScalabilityQuality;
	const Scalability::FQualityLevels Applied = Scalability::GetQualityLevels();
	const float PreviousPercentage = Percentage->GetFloat();
	const EConsoleVariableFlags Priority = static_cast<EConsoleVariableFlags>(Percentage->GetFlags() & ECVF_SetByMask);
	ON_SCOPE_EXIT
	{
		Context.Shutdown();
		Local->ScalabilityQuality = Saved;
		Scalability::SetQualityLevels(Applied);
		if (Priority == ECVF_SetByScalability)
		{
			Percentage->Set(PreviousPercentage, Priority);
		}
	};

	Local->ScalabilityQuality.ResolutionQuality = 0.0f;
	if (!TestTrue(TEXT("Open settings with automatic resolution"), Context.Initialize() && Context.OpenSettings()))
	{
		return false;
	}

	UGameSettingValueScalar* Scale = Context.Find<UGameSettingValueScalar>(TEXT("ResolutionScale"));
	if (!TestNotNull(TEXT("Resolution slider"), Scale))
	{
		return false;
	}

	TestEqual(TEXT("Auto is the default"), Scale->GetDefaultValue().Get(-1.0), 0.0);
	Scale->SetValue(0.75);
	TestEqual(TEXT("Manual resolution reaches the quality profile"), Local->ScalabilityQuality.ResolutionQuality, 75.0f);
	TestEqual(TEXT("Manual preview respects higher priority overrides"), Percentage->GetFloat(),
		Priority <= ECVF_SetByScalability ? 75.0f : PreviousPercentage);

	TSharedPtr<FUIActionBinding> Undo = Context.FindAction(EKeys::Z);
	if (!TestTrue(TEXT("Preview enables undo"), Undo.IsValid()))
	{
		return false;
	}
	Undo->OnExecuteAction.ExecuteIfBound();
	TestEqual(TEXT("Undo restores Auto"), Local->ScalabilityQuality.ResolutionQuality, 0.0f);
	TestEqual(TEXT("Undo releases the temporary renderer override"), Percentage->GetFloat(),
		Priority == ECVF_SetByScalability ? 0.0f : PreviousPercentage);
	Scale->SetValue(0.71);
	Scale->ResetToDefault();
	TestEqual(TEXT("Reset also releases the renderer override"), Percentage->GetFloat(),
		Priority == ECVF_SetByScalability ? 0.0f : PreviousPercentage);
	TestFalse(TEXT("Reset to the initial value clears Apply"), Context.FindAction(EKeys::F).IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsDependencyTest, "Arena.UI.Settings.DependentControls",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsDependencyTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsTests;
	FSettingsContext Context;
	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};
	if (!TestTrue(TEXT("Settings activate"), Context.Initialize() && Context.OpenSettings()))
	{
		return false;
	}

	UGameSettingValueDiscrete* Vibration = Context.Find<UGameSettingValueDiscrete>(TEXT("GamepadVibration"));
	if (!TestNotNull(TEXT("Vibration option"), Vibration))
	{
		return false;
	}

	const int32 InitialVibration = Vibration->GetDiscreteOptionIndex();
	Vibration->SetDiscreteOptionByIndex(1 - InitialVibration);
	TestEqual(TEXT("Vibration updates controller feedback"), static_cast<bool>(Context.Controller->bForceFeedbackEnabled), InitialVibration == 0);

	UGameSettingValueDiscrete* Language = Context.Find<UGameSettingValueDiscrete>(TEXT("Language"));
	UGameSettingValueDiscrete* Mode = Context.Find<UGameSettingValueDiscrete>(TEXT("ColorBlindMode"));
	UGameSettingValueDiscrete* Strength = Context.Find<UGameSettingValueDiscrete>(TEXT("ColorBlindStrength"));
	UGameSettingValueDiscrete* Window = Context.Find<UGameSettingValueDiscrete>(TEXT("WindowMode"));
	UGameSettingValueDiscrete* Resolution = Context.Find<UGameSettingValueDiscrete>(TEXT("Resolution"));
	UGameSettingValueDiscrete* VSync = Context.Find<UGameSettingValueDiscrete>(TEXT("VerticalSync"));
	if (!TestTrue(TEXT("Accessibility and display options exist"), Language && Mode && Strength && Window && Resolution && VSync))
	{
		return false;
	}

	const int32 InitialLanguage = Language->GetDiscreteOptionIndex();
	const int32 InitialMode = Mode->GetDiscreteOptionIndex();
	const int32 InitialStrength = Strength->GetDiscreteOptionIndex();
	const int32 InitialWindow = Window->GetDiscreteOptionIndex();
	const TArray<FString> Cultures = FTextLocalizationManager::Get().GetLocalizedCultureNames(ELocalizationLoadFlags::Game);
	TestTrue(TEXT("English and Simplified Chinese are bundled"), Cultures.Contains(TEXT("en")) && Cultures.Contains(TEXT("zh-Hans")));
	const TArray<FText> Languages = Language->GetDiscreteOptions();
	if (!TestEqual(TEXT("Only the two supported languages are offered"), Languages.Num(), 2))
	{
		return false;
	}
	TestEqual(TEXT("English uses its native name"), Languages[0].ToString(), FString(TEXT("English")));
	TestEqual(TEXT("Simplified Chinese uses its native name"), Languages[1].ToString(), FString(TEXT("简体中文")));
	const int32 DraftLanguage = InitialLanguage == 0 ? 1 : 0;
	Language->SetDiscreteOptionByIndex(DraftLanguage);
	FInternationalization& Internationalization = FInternationalization::Get();
	FInternationalization::FCultureStateSnapshot Culture;
	Internationalization.BackupCultureState(Culture);
	TestTrue(TEXT("Changing the locale triggers a real process culture change"),
		Internationalization.SetCurrentLocale(Culture.Locale == TEXT("en-US") ? TEXT("zh-CN") : TEXT("en-US")));
	TestEqual(TEXT("External culture changes preserve the draft language"), Language->GetDiscreteOptionIndex(), DraftLanguage);
	Internationalization.RestoreCultureState(Culture);
	TestTrue(TEXT("Language remains dirty after restoring the locale"), Language->HasChangedFromInitial());

	Mode->SetDiscreteOptionByIndex(0);
	TestFalse(TEXT("Correction strength requires an active mode"), Strength->GetEditState().IsEnabled());
	Mode->SetDiscreteOptionByIndex(1);
	TestTrue(TEXT("Correction strength re-enables"), Strength->GetEditState().IsEnabled());
	Strength->SetDiscreteOptionByIndex(InitialStrength == 5 ? 7 : 5);
	Window->SetDiscreteOptionByIndex(1);
	TestFalse(TEXT("Borderless follows the desktop"), Resolution->GetEditState().IsEnabled());
	TestFalse(TEXT("Borderless does not offer exclusive VSync"), VSync->GetEditState().IsEnabled());
	Window->SetDiscreteOptionByIndex(0);
	TestTrue(TEXT("Exclusive fullscreen unlocks VSync"), VSync->GetEditState().IsEnabled());

	TSharedPtr<FUIActionBinding> Undo = Context.FindAction(EKeys::Z);
	if (!TestTrue(TEXT("Dependent changes can be undone"), Undo.IsValid()))
	{
		return false;
	}
	Undo->OnExecuteAction.ExecuteIfBound();
	TestEqual(TEXT("Undo restores controller feedback"), static_cast<bool>(Context.Controller->bForceFeedbackEnabled), InitialVibration != 0);
	TestEqual(TEXT("Undo returns to the saved language"), Language->GetDiscreteOptionIndex(), InitialLanguage);
	TestEqual(TEXT("Undo restores color correction"), Mode->GetDiscreteOptionIndex(), InitialMode);
	TestEqual(TEXT("Undo restores strength even after disabling correction"), Strength->GetDiscreteOptionIndex(), InitialStrength);
	TestEqual(TEXT("Undo restores window mode"), Window->GetDiscreteOptionIndex(), InitialWindow);
	TestFalse(TEXT("Undo clears all staged changes"), Context.FindAction(EKeys::F).IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsBindingTest, "Arena.UI.Settings.KeyboardSlots",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsBindingTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsTests;
	FSettingsContext Context;
	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	if (!TestTrue(TEXT("Settings activate before gameplay"), Context.Initialize() && Context.OpenSettings()))
	{
		return false;
	}

	UArenaSettingKeyboardInput* Jump = Context.Find<UArenaSettingKeyboardInput>(TEXT("KBM_Input_Jump"));
	UEnhancedInputLocalPlayerSubsystem* Input = Context.Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
	const UEnhancedInputUserSettings* Settings = Input ? Input->GetUserSettings() : nullptr;
	const UEnhancedPlayerMappableKeyProfile* Profile = Settings ? Settings->GetActiveKeyProfile() : nullptr;
	if (!TestNotNull(TEXT("Jump is remappable before spawning a pawn"), Jump)
		|| !TestNotNull(TEXT("Player has a mapping profile"), Profile))
	{
		return false;
	}

	UInputMappingContext* Mappings = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Blueprints/Input/IMC_Default.IMC_Default"));
	UEnhancedPlayerInput* PlayerInput = Cast<UEnhancedPlayerInput>(Context.Controller->PlayerInput);
	if (!TestNotNull(TEXT("Default mapping context"), Mappings) || !TestNotNull(TEXT("Enhanced player input"), PlayerInput))
	{
		return false;
	}
	if (!Input->HasMappingContext(Mappings))
	{
		Input->AddMappingContext(Mappings, 0);
	}

	auto IsJumpKeyActive = [Input, PlayerInput](FKey Key)
	{
		FModifyContextOptions Options;
		Options.bForceImmediately = true;
		Input->RequestRebuildControlMappings(Options);
		return PlayerInput->GetEnhancedActionMappingsView().ContainsByPredicate([Key](const FEnhancedActionKeyMapping& Mapping)
		{
			return Mapping.Action && Mapping.Action->GetFName() == TEXT("IA_Jump") && Mapping.Key == Key;
		});
	};

	auto GetNonKeyboardKeys = [Profile]()
	{
		TSet<FKey> Keys;
		if (const FKeyMappingRow* Row = Profile->FindKeyMappingRow(TEXT("Jump")))
		{
			for (const FPlayerKeyMapping& Mapping : Row->Mappings)
			{
				const FKey Default = Mapping.GetDefaultKey();
				if (Default.IsGamepadKey() || Default.IsTouch())
				{
					Keys.Add(Mapping.GetCurrentKey());
				}
			}
		}
		return Keys;
	};

	const TSet<FKey> OtherKeys = GetNonKeyboardKeys();
	const FKey Primary = Jump->GetKey(0);
	const FKey Secondary = Jump->GetKey(1);
	FKey Replacement = EKeys::K;
	for (const FKey& Candidate : { EKeys::K, EKeys::L, EKeys::J })
	{
		if (Primary != Candidate && Secondary != Candidate)
		{
			Replacement = Candidate;
			break;
		}
	}
	TestFalse(TEXT("A movement key conflicts even though its mapping is fixed"), Jump->GetConflictingActions(EKeys::W).IsEmpty());
	TestFalse(TEXT("The alternate movement key also conflicts"), Jump->GetConflictingActions(EKeys::Up).IsEmpty());
	TestTrue(TEXT("Jump includes controller and touch mappings"), OtherKeys.Num() >= 2);
	TestFalse(TEXT("Controller buttons are rejected as keyboard shortcuts"), Jump->ChangeBinding(1, EKeys::Gamepad_FaceButton_Right));
	TestTrue(TEXT("Assign a second keyboard slot"), Jump->ChangeBinding(1, Replacement));
	TestEqual(TEXT("Primary shortcut survives"), Jump->GetKey(0), Primary);
	TestEqual(TEXT("Secondary shortcut is assigned"), Jump->GetKey(1), Replacement);
	TestTrue(TEXT("New key actually maps to Jump in player input"), IsJumpKeyActive(Replacement));
	TestTrue(TEXT("Controller and touch survive keyboard editing"), GetNonKeyboardKeys().Includes(OtherKeys));
	TestTrue(TEXT("The same key can move to the primary slot"), Jump->ChangeBinding(0, Replacement));
	TestFalse(TEXT("One key cannot occupy both slots"), Jump->GetKey(1).IsValid());

	TSharedPtr<FUIActionBinding> Undo = Context.FindAction(EKeys::Z);
	if (!TestTrue(TEXT("Remapping offers Undo"), Undo.IsValid()))
	{
		return false;
	}

	Undo->OnExecuteAction.ExecuteIfBound();
	TestEqual(TEXT("Restore original primary"), Jump->GetKey(0), Primary);
	TestEqual(TEXT("Restore the second slot even when unbound"), Jump->GetKey(1), Secondary);
	TestTrue(TEXT("Controller and touch survive rollback"), GetNonKeyboardKeys().Includes(OtherKeys));
	TestFalse(TEXT("Undo removes the new key from player input"), IsJumpKeyActive(Replacement));
	if (Primary.IsValid())
	{
		TestTrue(TEXT("Undo restores the original Jump key in player input"), IsJumpKeyActive(Primary));
	}
	TestFalse(TEXT("Binding is clean after undo"), Jump->HasChangedFromInitial());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsGamepadTest, "Arena.UI.Settings.GamepadInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsGamepadTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsTests;
	FSettingsContext Context;
	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	if (!TestTrue(TEXT("Local player initializes"), Context.Initialize()))
	{
		return false;
	}

	const UArenaInputConfig* Config = LoadObject<UArenaInputConfig>(nullptr, TEXT("/Game/Blueprints/Input/DA_InputConfig.DA_InputConfig"));
	const UInputMappingContext* Mappings = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Blueprints/Input/IMC_Default.IMC_Default"));
	if (!TestNotNull(TEXT("Production input tags"), Config) || !TestNotNull(TEXT("Production mappings"), Mappings))
	{
		return false;
	}

	const UInputAction* Mouse = Config->FindNativeInputActionForTag(FGameplayTag::RequestGameplayTag(TEXT("InputTag.LookMouse")));
	const UInputAction* Look = Config->FindNativeInputActionForTag(FGameplayTag::RequestGameplayTag(TEXT("InputTag.LookGamepad")));
	TestTrue(TEXT("Stick and mouse use independent actions"), Mouse && Look && Mouse != Look);

	const UArenaGamepadDeadZone* Left = nullptr;
	const UArenaGamepadDeadZone* Right = nullptr;
	for (const FEnhancedActionKeyMapping& Mapping : Mappings->GetMappings())
	{
		for (const UInputModifier* Modifier : Mapping.Modifiers)
		{
			if (const UArenaGamepadDeadZone* DeadZone = Cast<UArenaGamepadDeadZone>(Modifier))
			{
				if (Mapping.Key == EKeys::Gamepad_Left2D)
				{
					Left = DeadZone;
				}
				else if (Mapping.Key == EKeys::Gamepad_Right2D)
				{
					Right = DeadZone;
					TestTrue(TEXT("Right stick drives gamepad look"), Mapping.Action == Look);
				}
			}
		}
	}
	if (!TestTrue(TEXT("Both sticks have independent dead zones"), Left && Right && !Left->bLookStick && Right->bLookStick))
	{
		return false;
	}

	UArenaSettingsShared* Shared = Context.Player->GetSharedSettings();
	Shared->SetGamepadMoveStickDeadZone(0.2f);
	Shared->SetGamepadLookStickDeadZone(0.6f);
	UEnhancedPlayerInput* PlayerInput = NewObject<UEnhancedPlayerInput>(Context.Controller);
	const FInputActionValue SmallInput(FVector2D(0.4, 0.3));
	TestTrue(TEXT("Input without a local player has no player-specific dead zone"),
		Right->ModifyRaw(nullptr, SmallInput, 0.016f).Get<FVector2D>().Equals(SmallInput.Get<FVector2D>()));
	const FVector2D Movement = Left->ModifyRaw(PlayerInput, SmallInput, 0.016f).Get<FVector2D>();
	TestTrue(TEXT("Movement is scaled radially"), Movement.Equals(FVector2D(0.3, 0.225), 0.0001));
	TestTrue(TEXT("Same deflection is inside the look dead zone"), Right->ModifyRaw(PlayerInput, SmallInput, 0.016f).Get<FVector2D>().IsNearlyZero());
	TestTrue(TEXT("Full deflection remains full scale"),
		Right->ModifyRaw(PlayerInput, FInputActionValue(FVector2D(1.0, 0.0)), 0.016f).Get<FVector2D>().Equals(FVector2D(1.0, 0.0)));

	Context.Controller->Possess(Context.World->SpawnActor<APawn>());
	Shared->SetLookSensitivityPreset(EArenaGamepadSensitivity::Normal);
	Shared->SetGamepadInvertHorizontalAxis(false);
	Shared->SetGamepadInvertVerticalAxis(false);
	auto Turn = [&Context](float DeltaTime)
	{
		Context.World->DeltaTimeSeconds = DeltaTime;
		Context.Controller->RotationInput = FRotator::ZeroRotator;
		Context.Controller->Input_LookGamepad(FInputActionValue(FVector2D(0.5, 0.25)));
		return Context.Controller->RotationInput;
	};

	const FRotator Baseline = Turn(1.0f / 60.0f);
	TestFalse(TEXT("Gamepad reaches the controller"), Baseline.IsNearlyZero());
	TestTrue(TEXT("Two half steps give the same turn"), (Turn(1.0f / 120.0f) * 2.0).Equals(Baseline));
	Shared->SetLookSensitivityPreset(EArenaGamepadSensitivity::FastPlus);
	Shared->SetGamepadInvertHorizontalAxis(true);
	const FRotator Fast = Turn(1.0f / 60.0f);
	TestTrue(TEXT("Faster stick and horizontal inversion"), FMath::IsNearlyEqual(Fast.Yaw, -2.0 * Baseline.Yaw));
	TestTrue(TEXT("Vertical axis scales independently"), FMath::IsNearlyEqual(Fast.Pitch, 2.0 * Baseline.Pitch));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsServerFrameRateTest, "Arena.UI.Settings.ServerFrameRate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsServerFrameRateTest::RunTest(const FString& Parameters)
{
	ArenaSettingsTests::FSettingsContext Context;
	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};
	if (!TestTrue(TEXT("Standalone world"), Context.Initialize()))
	{
		return false;
	}

	AArenaGameState* State = Context.World->SpawnActor<AArenaGameState>();
	if (!TestNotNull(TEXT("Game state"), State))
	{
		return false;
	}

	State->UpdateServerTimeSeconds();
	TestEqual(TEXT("Standalone clock leaves the server rate unavailable"), State->GetServerFrameRate(), uint16(0));
	State->SampleServerFrameRate(100, 5.0);
	State->SampleServerFrameRate(112, 5.75);
	TestEqual(TEXT("No partial sample before one real second"), State->GetServerFrameRate(), uint16(0));
	State->SampleServerFrameRate(124, 6.0);
	TestEqual(TEXT("Exactly one second counts the whole interval"), State->GetServerFrameRate(), uint16(24));
	State->SampleServerFrameRate(130, 6.5);
	TestEqual(TEXT("Partial sample preserves the last reading"), State->GetServerFrameRate(), uint16(24));
	State->SampleServerFrameRate(245, 8.0);
	TestEqual(TEXT("Longer interval averages and rounds to nearest"), State->GetServerFrameRate(), uint16(61));
	State->SampleServerFrameRate(245, 9.0);
	TestEqual(TEXT("A valid sample never uses the unavailable sentinel"), State->GetServerFrameRate(), uint16(1));
	State->SampleServerFrameRate(1ull << 34, 10.0);
	TestEqual(TEXT("Clamp before narrowing a large frame count"), State->GetServerFrameRate(), uint16(MAX_uint16));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsAudioMixTest, "Arena.UI.Settings.VolumeRoutes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsAudioMixTest::RunTest(const FString& Parameters)
{
	const TCHAR* Section = TEXT("/Script/Arena.ArenaAudioSettings");
	FString MixPath;
	GConfig->GetString(Section, TEXT("UserSettingsControlBusMix"), MixPath, GGameIni);
	const USoundControlBusMix* Mix = LoadObject<USoundControlBusMix>(nullptr, *MixPath);
	if (!TestNotNull(TEXT("The configured user mix loads"), Mix))
	{
		return false;
	}

	TSet<const USoundControlBus*> UniqueBuses;
	for (const TCHAR* Channel : { TEXT("Overall"), TEXT("Music"), TEXT("SoundFX"), TEXT("UI"), TEXT("VoiceChat") })
	{
		const FString ConfigKey = FString(Channel) + TEXT("VolumeControlBus");
		FString BusPath;
		GConfig->GetString(Section, *ConfigKey, BusPath, GGameIni);
		const USoundControlBus* Bus = LoadObject<USoundControlBus>(nullptr, *BusPath);
		if (TestNotNull(ConfigKey, Bus))
		{
			UniqueBuses.Add(Bus);
			TestTrue(FString::Printf(TEXT("%s has a user mix stage"), Channel),
				Mix->MixStages.ContainsByPredicate([Bus](const FSoundControlBusMixStage& Stage)
				{
					return Stage.Bus == Bus;
				}));
		}
	}
	TestEqual(TEXT("Five independently adjustable channels"), UniqueBuses.Num(), 5);

	const UAudioSettings* Audio = GetDefault<UAudioSettings>();
	const USoundClass* Effects = Cast<USoundClass>(Audio->DefaultSoundClassName.TryLoad());
	const USoundClass* Voice = Cast<USoundClass>(Audio->VoiPSoundClass.TryLoad());
	TestTrue(TEXT("Default sounds follow the effects channel"), Effects && Effects->GetFName() == TEXT("SFX"));
	TestTrue(TEXT("Voice uses its own sound class"), Voice && Voice->GetFName() == TEXT("VoiceChat"));

	const UArenaAudioSettings* MixSettings = GetDefault<UArenaAudioSettings>();
	TestFalse(TEXT("High dynamic range has a processing chain"), MixSettings->HDRAudioSubmixEffectChain.IsEmpty());
	for (const FArenaSubmixEffectChainMap& Chain : MixSettings->HDRAudioSubmixEffectChain)
	{
		TestNotNull(TEXT("Dynamic range target submix loads"), Chain.Submix.LoadSynchronous());
		TestFalse(TEXT("Dynamic range chain contains a processor"), Chain.SubmixEffectChain.IsEmpty());
		for (const TSoftObjectPtr<USoundEffectSubmixPreset>& Preset : Chain.SubmixEffectChain)
		{
			TestNotNull(TEXT("Dynamic range preset loads"), Preset.LoadSynchronous());
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingsPerformanceTest, "Arena.UI.Settings.PerformanceReadouts",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSettingsPerformanceTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingsTests;
	FSettingsContext Context;
	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	if (!TestTrue(TEXT("Settings activate"), Context.Initialize() && Context.OpenSettings()))
	{
		return false;
	}

	UClass* LayoutClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/UI/W_OverallUILayout.W_OverallUILayout_C"));
	if (!TestNotNull(TEXT("Production layout loads"), LayoutClass))
	{
		return false;
	}

	UUserWidget* Layout = CreateWidget<UUserWidget>(Context.Controller, LayoutClass);
	if (!TestNotNull(TEXT("Layout instantiates"), Layout))
	{
		return false;
	}

	const TSharedRef<SWidget> Slate = Layout->TakeWidget();
	for (int32 Index = 0; Index < static_cast<int32>(EArenaDisplayablePerformanceStat::Count); ++Index)
	{
		const FString StatName = StaticEnum<EArenaDisplayablePerformanceStat>()->GetNameStringByValue(Index);
		const FName WidgetName(*(TEXT("Perf") + StatName));
		const FName SettingName(*FString::Printf(TEXT("PerfStat_%d"), Index));
		UArenaPerformanceReadout* Readout = Cast<UArenaPerformanceReadout>(Layout->GetWidgetFromName(WidgetName));
		UGameSettingValueDiscrete* Setting = Context.Find<UGameSettingValueDiscrete>(SettingName);
		if (!TestNotNull(StatName + TEXT(" has a readout"), Readout)
			|| !TestNotNull(StatName + TEXT(" has a setting"), Setting))
		{
			return false;
		}

		UWidget* Root = Readout->GetWidgetFromName(TEXT("ReadoutRoot"));
		const UTextBlock* Value = Cast<UTextBlock>(Readout->GetWidgetFromName(TEXT("MetricValue")));
		if (!TestNotNull(TEXT("Readout has a root"), Root) || !TestNotNull(TEXT("Readout has a value"), Value))
		{
			return false;
		}

		Setting->RefreshEditableState();
		TestTrue(StatName + TEXT(" is adjustable"), Setting->GetEditState().IsEnabled());
		const int32 SavedMode = Setting->GetDiscreteOptionIndex();
		Setting->SetDiscreteOptionByIndex(0);
		TestFalse(StatName + TEXT(" takes no space when hidden"), Root->IsVisible());
		Setting->SetDiscreteOptionByIndex(3);
		TestTrue(StatName + TEXT(" enables its own readout"), Root->IsVisible());
		TestFalse(StatName + TEXT(" has an initial sample or unavailable marker"), Value->GetText().IsEmpty());
		if (Index == static_cast<int32>(EArenaDisplayablePerformanceStat::ServerFPS))
		{
			TestEqual(TEXT("Offline server rate never reports local FPS"), Value->GetText().ToString(), FString(TEXT("N/A")));
		}
		Setting->SetDiscreteOptionByIndex(SavedMode);
	}
	TestFalse(TEXT("Restoring the original mode removes Undo"), Context.FindAction(EKeys::Z).IsValid());
	return true;
}

#endif
