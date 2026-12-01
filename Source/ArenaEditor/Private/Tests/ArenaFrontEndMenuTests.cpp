// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetCompilingManager.h"
#include "CommonSessionSubsystem.h"
#include "CommonUserSubsystem.h"
#include "Components/Image.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "ImageUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RenderingThread.h"
#include "Serialization/BufferArchive.h"
#include "ShaderCompiler.h"
#include "Slate/WidgetRenderer.h"
#include "UI/ArenaMainMenuWidget.h"
#include "UI/ArenaMenuNavButton.h"
#include "UI/ArenaStartupWidget.h"
#include "UI/ArenaUIColorLibrary.h"

namespace ArenaFrontEndMenuTests
{
	struct FMenuTestContext
	{
		UGameInstance* GameInstance = nullptr;
		UWorld* World = nullptr;
		ULocalPlayer* LocalPlayer = nullptr;
		APlayerController* PlayerController = nullptr;

		bool Initialize()
		{
			GameInstance = NewObject<UGameInstance>(GEngine);
			if (!GameInstance)
			{
				return false;
			}

			GameInstance->InitializeStandalone();
			World = GameInstance->GetWorld();
			if (!World)
			{
				return false;
			}

			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();

			PlayerController = World->SpawnActor<APlayerController>();
			LocalPlayer = NewObject<ULocalPlayer>(GEngine);
			if (!PlayerController || !LocalPlayer)
			{
				return false;
			}

			GameInstance->AddLocalPlayer(LocalPlayer, FPlatformUserId::CreateFromInternalId(0));
			PlayerController->SetPlayer(LocalPlayer);
			return true;
		}

		void Shutdown()
		{
			if (GameInstance)
			{
				GameInstance->Shutdown();
			}

			if (World)
			{
				World->DestroyWorld(false);
				GEngine->DestroyWorldContext(World);
			}
		}
	};

	bool CheckColorClose(const FLinearColor& Actual, const FLinearColor& Expected)
	{
		return FMath::IsNearlyEqual(Actual.R, Expected.R, 0.01f)
			&& FMath::IsNearlyEqual(Actual.G, Expected.G, 0.01f)
			&& FMath::IsNearlyEqual(Actual.B, Expected.B, 0.01f);
	}

	void CapturePreviewIfRendering(UUserWidget* Widget, const FString& FileName)
	{
		if (!FApp::CanEverRender() || !Widget)
		{
			return;
		}

		FAssetCompilingManager::Get().FinishAllCompilation();
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}

		TSharedRef<SWidget> SlateWidget = Widget->TakeWidget();
		FWidgetRenderer Renderer(false, true);
		for (int32 Warmup = 0; Warmup < 3; ++Warmup)
		{
			Renderer.DrawWidget(SlateWidget, FVector2D(1920.0f, 1080.0f));
			FlushRenderingCommands();
			FAssetCompilingManager::Get().FinishAllCompilation();
			if (GShaderCompilingManager)
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
		}
		UTextureRenderTarget2D* RenderTarget = Renderer.DrawWidget(SlateWidget, FVector2D(1920.0f, 1080.0f));
		FlushRenderingCommands();
		if (!RenderTarget)
		{
			return;
		}

		FBufferArchive PngBytes;
		if (FImageUtils::ExportRenderTarget2DAsPNG(RenderTarget, PngBytes))
		{
			const FString OutPath = FPaths::ProjectSavedDir() / TEXT("FrontEndPreview") / FileName;
			FFileHelper::SaveArrayToFile(PngBytes, *OutPath);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaFrontEndStartupLifecycleTest, "Arena.UI.FrontEnd.StartupLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaFrontEndStartupLifecycleTest::RunTest(const FString& Parameters)
{
	ArenaFrontEndMenuTests::FMenuTestContext Context;
	if (!TestTrue(TEXT("Test context initialized"), Context.Initialize()))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	UClass* StartupClass = LoadClass<UArenaStartupWidget>(nullptr, TEXT("/Game/UI/Menu/W_ArenaStartup.W_ArenaStartup_C"));
	if (!TestNotNull(TEXT("W_ArenaStartup loads as UArenaStartupWidget"), StartupClass))
	{
		return false;
	}

	UArenaStartupWidget* StartupWidget = CreateWidget<UArenaStartupWidget>(Context.PlayerController, StartupClass);
	if (!TestNotNull(TEXT("W_ArenaStartup instance created"), StartupWidget))
	{
		return false;
	}

	const TOptional<FUIInputConfig> InputConfig = StartupWidget->GetDesiredInputConfig();
	TestTrue(TEXT("Startup widget provides explicit Menu input config"),
		InputConfig.IsSet() && InputConfig->GetInputMode() == ECommonInputMode::Menu);

	TSharedRef<SWidget> StartupSlate = StartupWidget->TakeWidget();
	StartupWidget->ActivateWidget();
	ArenaFrontEndMenuTests::CapturePreviewIfRendering(StartupWidget, TEXT("startup-waiting.png"));

	const FArenaStartupStatusSnapshot InitialSnapshot = StartupWidget->GetStartupSnapshot();
	TestEqual(TEXT("Initial state is WaitingForInput"), InitialSnapshot.State, EArenaStartupState::WaitingForInput);
	TestFalse(TEXT("Initial headline is populated"), InitialSnapshot.HeadlineText.IsEmpty());
	TestFalse(TEXT("Initial detail is populated"), InitialSnapshot.DetailText.IsEmpty());
	TestFalse(TEXT("Initial online service name is populated"), InitialSnapshot.OnlineServiceName.IsEmpty());
	TestFalse(TEXT("Initial build info is populated"), InitialSnapshot.BuildInfoText.IsEmpty());
	TestFalse(TEXT("Initial state is not busy"), InitialSnapshot.bIsBusy);

	const FArenaSharedPalette SharedPalette = UArenaUIColorLibrary::GetSharedPalette();
	const FLinearColor Team1Primary = UArenaUIColorLibrary::GetTeamColor(1, EArenaFactionColorRole::Primary);
	const FLinearColor Team2Primary = UArenaUIColorLibrary::GetTeamColor(2, EArenaFactionColorRole::Primary);

	if (UImage* BgImage = Cast<UImage>(StartupWidget->GetWidgetFromName(TEXT("BackgroundImage"))))
	{
		UMaterialInstanceDynamic* Mid = BgImage->GetDynamicMaterial();
		if (TestNotNull(TEXT("BackgroundImage dynamic material exists"), Mid))
		{
			FLinearColor ColorValue = FLinearColor::Transparent;
			TestTrue(TEXT("BackgroundImage BackgroundColor matches Shared.Background"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("BackgroundColor")), ColorValue)
				&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, SharedPalette.Background));
			TestTrue(TEXT("BackgroundImage Team1PrimaryColor matches Team 1 Orange Primary"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team1PrimaryColor")), ColorValue)
				&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team1Primary));
			TestTrue(TEXT("BackgroundImage Team2PrimaryColor matches Team 2 Cyan Primary"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team2PrimaryColor")), ColorValue)
				&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team2Primary));

			// Capture a second frame offset in time to verify animated translucent light-flow progression.
			Mid->SetScalarParameterValue(TEXT("TimeOffset"), 1.8f);
			ArenaFrontEndMenuTests::CapturePreviewIfRendering(StartupWidget, TEXT("startup-waiting-flow.png"));
			Mid->SetScalarParameterValue(TEXT("TimeOffset"), 0.0f);
		}
	}
	else
	{
		AddError(TEXT("BackgroundImage widget missing from W_ArenaStartup"));
	}

	if (UUserWidget* BrandTitle = Cast<UUserWidget>(StartupWidget->GetWidgetFromName(TEXT("BrandTitleWidget"))))
	{
		if (UImage* Slashes = Cast<UImage>(BrandTitle->GetWidgetFromName(TEXT("SlashesImage"))))
		{
			UMaterialInstanceDynamic* Mid = Slashes->GetDynamicMaterial();
			if (TestNotNull(TEXT("BrandTitle SlashesImage dynamic material exists"), Mid))
			{
				FLinearColor AccentColor = FLinearColor::Transparent;
				float ModeValue = -1.0f;
				TestTrue(TEXT("BrandTitle SlashesImage AccentColor matches Shared.Text"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("AccentColor")), AccentColor)
					&& ArenaFrontEndMenuTests::CheckColorClose(AccentColor, SharedPalette.Text));
				TestTrue(TEXT("BrandTitle SlashesImage Mode is 3 (fading slanted bars)"),
					Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Mode")), ModeValue)
					&& FMath::IsNearlyEqual(ModeValue, 3.0f, 0.01f));
			}
		}
		else
		{
			AddError(TEXT("SlashesImage widget missing from BrandTitleWidget"));
		}

		if (UImage* ClashBar = Cast<UImage>(BrandTitle->GetWidgetFromName(TEXT("ClashBarImage"))))
		{
			UMaterialInstanceDynamic* Mid = ClashBar->GetDynamicMaterial();
			if (TestNotNull(TEXT("BrandTitle ClashBarImage dynamic material exists"), Mid))
			{
				FLinearColor ColorValue = FLinearColor::Transparent;
				TestTrue(TEXT("ClashBarImage Team1Color parameter exists"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team1Color")), ColorValue));
				TestTrue(TEXT("ClashBarImage Team1Color matches Team 1 Orange Primary"),
					ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team1Primary));
				TestTrue(TEXT("ClashBarImage Team2Color parameter exists"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team2Color")), ColorValue));
				TestTrue(TEXT("ClashBarImage Team2Color matches Team 2 Cyan Primary"),
					ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team2Primary));
			}
		}
		else
		{
			AddError(TEXT("ClashBarImage widget missing from BrandTitleWidget"));
		}
	}
	else
	{
		AddError(TEXT("BrandTitleWidget missing from W_ArenaStartup"));
	}

	if (UImage* PromptRails = Cast<UImage>(StartupWidget->GetWidgetFromName(TEXT("PromptRailsImage"))))
	{
		UMaterialInstanceDynamic* Mid = PromptRails->GetDynamicMaterial();
		if (TestNotNull(TEXT("PromptRailsImage dynamic material exists"), Mid))
		{
			FLinearColor AccentColor = FLinearColor::Transparent;
			TestTrue(TEXT("PromptRailsImage AccentColor parameter exists"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("AccentColor")), AccentColor));
			TestTrue(TEXT("PromptRailsImage AccentColor matches Shared.Text"),
				ArenaFrontEndMenuTests::CheckColorClose(AccentColor, SharedPalette.Text));
		}
	}
	else
	{
		AddError(TEXT("PromptRailsImage widget missing from W_ArenaStartup"));
	}

	// Trigger start and verify duplicate calls do not crash.
	StartupWidget->RequestStartGame();
	StartupWidget->RequestStartGame();

	// If login failed (e.g. without an active online backend), verify actionable failure recovery state and Critical accent.
	const FArenaStartupStatusSnapshot PostStartSnapshot = StartupWidget->GetStartupSnapshot();
	if (PostStartSnapshot.State == EArenaStartupState::LoginFailed)
	{
		TestTrue(TEXT("LoginFailed allows Retry"), PostStartSnapshot.bCanRetryLogin);
		TestTrue(TEXT("LoginFailed allows Continue Offline"), PostStartSnapshot.bCanContinueOffline);
		ArenaFrontEndMenuTests::CapturePreviewIfRendering(StartupWidget, TEXT("startup-failed.png"));

		if (UImage* PromptRails = Cast<UImage>(StartupWidget->GetWidgetFromName(TEXT("PromptRailsImage"))))
		{
			if (UMaterialInstanceDynamic* Mid = PromptRails->GetDynamicMaterial())
			{
				FLinearColor AccentColor = FLinearColor::Transparent;
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("AccentColor")), AccentColor);
				TestTrue(TEXT("LoginFailed PromptRailsImage uses Shared.Critical"),
					ArenaFrontEndMenuTests::CheckColorClose(AccentColor, SharedPalette.Critical));
			}
		}
	}

	// Deactivate and reactivate to verify clean subscription lifecycle.
	StartupWidget->DeactivateWidget();
	StartupWidget->ActivateWidget();
	TestEqual(TEXT("Reactivated state resets to WaitingForInput"),
		StartupWidget->GetStartupSnapshot().State, EArenaStartupState::WaitingForInput);
	StartupWidget->DeactivateWidget();

	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaFrontEndMainMenuLifecycleTest, "Arena.UI.FrontEnd.MainMenuLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaFrontEndMainMenuLifecycleTest::RunTest(const FString& Parameters)
{
	ArenaFrontEndMenuTests::FMenuTestContext Context;
	if (!TestTrue(TEXT("Test context initialized"), Context.Initialize()))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	UClass* MainMenuClass = LoadClass<UArenaMainMenuWidget>(nullptr, TEXT("/Game/UI/Menu/W_MainMenu.W_MainMenu_C"));
	if (!TestNotNull(TEXT("W_MainMenu loads as UArenaMainMenuWidget"), MainMenuClass))
	{
		return false;
	}

	UArenaMainMenuWidget* MainMenu = CreateWidget<UArenaMainMenuWidget>(Context.PlayerController, MainMenuClass);
	if (!TestNotNull(TEXT("W_MainMenu instance created"), MainMenu))
	{
		return false;
	}

	const TOptional<FUIInputConfig> InputConfig = MainMenu->GetDesiredInputConfig();
	TestTrue(TEXT("MainMenu provides explicit Menu input config"),
		InputConfig.IsSet() && InputConfig->GetInputMode() == ECommonInputMode::Menu);

	TSharedRef<SWidget> MainMenuSlate = MainMenu->TakeWidget();
	MainMenu->ActivateWidget();
	ArenaFrontEndMenuTests::CapturePreviewIfRendering(MainMenu, TEXT("mainmenu-default.png"));

	// Verify all 5 nav blades exist and carry expected semantic metadata.
	const TCHAR* NonDestructiveNames[] = {
		TEXT("QuickplayButton"),
		TEXT("HostGameButton"),
		TEXT("BrowseServersButton"),
		TEXT("SettingsButton")
	};
	for (const TCHAR* Name : NonDestructiveNames)
	{
		UArenaMenuNavButton* Blade = Cast<UArenaMenuNavButton>(MainMenu->GetWidgetFromName(Name));
		if (TestNotNull(Name, Blade))
		{
			TestFalse(FString::Printf(TEXT("%s is non-destructive"), Name), Blade->GetIsDestructive());
		}
	}

	UArenaMenuNavButton* QuitBlade = Cast<UArenaMenuNavButton>(MainMenu->GetWidgetFromName(TEXT("QuitGameButton")));
	if (TestNotNull(TEXT("QuitGameButton"), QuitBlade))
	{
		TestTrue(TEXT("QuitGameButton is marked destructive"), QuitBlade->GetIsDestructive());
	}

	// Verify host session request contract matches existing production lobby defaults.
	if (UCommonSession_HostSessionRequest* HostRequest = MainMenu->CreateHostSessionRequest())
	{
		TestEqual(TEXT("HostRequest OnlineMode is Online"), HostRequest->OnlineMode, ECommonSessionOnlineMode::Online);
		TestEqual(TEXT("HostRequest MapID is Map:/Game/Maps/Lobby"),
			HostRequest->MapID, FPrimaryAssetId(FName(TEXT("Map")), FName(TEXT("/Game/Maps/Lobby"))));
		TestEqual(TEXT("HostRequest MaxPlayerCount is 6"), HostRequest->MaxPlayerCount, 6);
		TestTrue(TEXT("HostRequest uses lobbies"), HostRequest->bUseLobbies);
	}
	else
	{
		AddError(TEXT("CreateHostSessionRequest returned null"));
	}

	// Verify snapshots contain real data only (no fake latency or fake server count).
	const FArenaMainMenuProfileSnapshot Profile = MainMenu->GetProfileSnapshot();
	const FArenaMainMenuPlaylistSnapshot Playlist = MainMenu->GetPlaylistSnapshot();
	const FArenaMainMenuSystemSnapshot System = MainMenu->GetSystemSnapshot();

	TestFalse(TEXT("Profile DisplayName is non-empty"), Profile.DisplayName.IsEmpty());
	TestFalse(TEXT("Profile ServiceDetail has no fake 24ms latency"), Profile.ServiceDetailText.ToString().Contains(TEXT("24ms")));
	TestEqual(TEXT("Playlist format matches 6 players (3V3 TDM)"), Playlist.FormatBadgeText.ToString(), TEXT("3V3 TDM"));
	TestEqual(TEXT("Playlist player cap text"), Playlist.PlayerCapText.ToString(), TEXT("MAX 6 PLAYERS"));
	TestFalse(TEXT("System BuildInfoText is non-empty"), System.BuildInfoText.IsEmpty());
	TestFalse(TEXT("System LinkStatusDetail is non-empty"), System.LinkStatusDetail.IsEmpty());

	// Verify shared and faction palette colors on cards and dual faction bar.
	const FArenaSharedPalette SharedPalette = UArenaUIColorLibrary::GetSharedPalette();
	const FLinearColor Team1Primary = UArenaUIColorLibrary::GetTeamColor(1, EArenaFactionColorRole::Primary);
	const FLinearColor Team2Primary = UArenaUIColorLibrary::GetTeamColor(2, EArenaFactionColorRole::Primary);

	for (const TCHAR* CardName : { TEXT("ProfileCardFrame"), TEXT("PlaylistCardFrame"), TEXT("LinkCardFrame") })
	{
		if (UImage* Card = Cast<UImage>(MainMenu->GetWidgetFromName(CardName)))
		{
			if (UMaterialInstanceDynamic* Mid = Card->GetDynamicMaterial())
			{
				FLinearColor GlassColor = FLinearColor::Transparent;
				TestTrue(FString::Printf(TEXT("%s GlassColor parameter exists"), CardName),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("GlassColor")), GlassColor));
				TestTrue(FString::Printf(TEXT("%s GlassColor matches Shared.Panel"), CardName),
					ArenaFrontEndMenuTests::CheckColorClose(GlassColor, SharedPalette.Panel));
			}
		}
		else
		{
			AddError(FString::Printf(TEXT("%s missing from W_MainMenu"), CardName));
		}
	}

	if (UImage* Team1Bar = Cast<UImage>(MainMenu->GetWidgetFromName(TEXT("Team1BarImage"))))
	{
		TestTrue(TEXT("Team1BarImage matches Team 1 Orange Primary"),
			ArenaFrontEndMenuTests::CheckColorClose(Team1Bar->GetColorAndOpacity(), Team1Primary));
	}
	else
	{
		AddError(TEXT("Team1BarImage missing from W_MainMenu"));
	}

	if (UImage* Team2Bar = Cast<UImage>(MainMenu->GetWidgetFromName(TEXT("Team2BarImage"))))
	{
		TestTrue(TEXT("Team2BarImage matches Team 2 Cyan Primary"),
			ArenaFrontEndMenuTests::CheckColorClose(Team2Bar->GetColorAndOpacity(), Team2Primary));
	}
	else
	{
		AddError(TEXT("Team2BarImage missing from W_MainMenu"));
	}

	// Verify nav blade busy state and focus bracket toggling.
	if (UArenaMenuNavButton* QuickBlade = Cast<UArenaMenuNavButton>(MainMenu->GetWidgetFromName(TEXT("QuickplayButton"))))
	{
		QuickBlade->SetBusy(true, FText::FromString(TEXT("MATCHMAKING")));
		TestTrue(TEXT("QuickplayButton reports busy"), QuickBlade->GetIsBusy());
		TestFalse(TEXT("QuickplayButton interaction disabled while busy"), QuickBlade->IsInteractionEnabled());
		ArenaFrontEndMenuTests::CapturePreviewIfRendering(MainMenu, TEXT("mainmenu-busy.png"));

		if (UWidget* Spinner = QuickBlade->GetWidgetFromName(TEXT("BusySpinnerImage")))
		{
			TestNotEqual(TEXT("BusySpinnerImage visible while busy"), Spinner->GetVisibility(), ESlateVisibility::Collapsed);
		}

		QuickBlade->SetBusy(false, FText::GetEmpty());
		TestFalse(TEXT("QuickplayButton clears busy"), QuickBlade->GetIsBusy());
		TestTrue(TEXT("QuickplayButton interaction restored"), QuickBlade->IsInteractionEnabled());

		if (UWidget* FocusBrackets = QuickBlade->GetWidgetFromName(TEXT("FocusBracketsImage")))
		{
			TestEqual(TEXT("FocusBracketsImage collapsed when unfocused"), FocusBrackets->GetVisibility(), ESlateVisibility::Collapsed);
		}
	}

	// Deactivate and reactivate cleanly.
	MainMenu->DeactivateWidget();
	MainMenu->ActivateWidget();
	MainMenu->DeactivateWidget();

	return !HasAnyErrors();
}

#endif
