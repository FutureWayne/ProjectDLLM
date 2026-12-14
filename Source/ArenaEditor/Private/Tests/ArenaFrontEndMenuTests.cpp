// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetCompilingManager.h"
#include "Blueprint/WidgetTree.h"
#include "CommonActionWidget.h"
#include "CommonButtonBase.h"
#include "CommonSessionSubsystem.h"
#include "CommonUserSubsystem.h"
#include "Components/Border.h"
#include "Components/DynamicEntryBox.h"
#include "Components/EditableText.h"
#include "Components/ListView.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/RetainerBox.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "ImageUtils.h"
#include "Input/CommonBoundActionButton.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/WidgetPath.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Messaging/CommonGameDialog.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "RenderingThread.h"
#include "Serialization/BufferArchive.h"
#include "ShaderCompiler.h"
#include "Slate/WidgetRenderer.h"
#include "UI/ArenaConfirmationScreen.h"
#include "UI/ArenaMainMenuWidget.h"
#include "UI/ArenaMenuNavButton.h"
#include "UI/ArenaStartupWidget.h"
#include "UI/ArenaUIColorLibrary.h"
#include "Widgets/Input/SEditableText.h"

namespace ArenaFrontEndMenuTests
{
	struct FMenuTestContext
	{
		UGameInstance* GameInstance = nullptr;
		UWorld* World = nullptr;
		ULocalPlayer* LocalPlayer = nullptr;
		APlayerController* PlayerController = nullptr;

		bool Initialize(bool bNeedsViewport = false)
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

			if (bNeedsViewport)
			{
				UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
				Viewport->Init(*GameInstance->GetWorldContext(), GameInstance, false);
				GameInstance->GetWorldContext()->GameViewport = Viewport;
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

	void CapturePreviewIfRendering(UUserWidget* Widget, const FString& FileName, float WarmupDeltaSeconds = 0.0f, bool bGammaCorrect = false)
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
		FWidgetRenderer Renderer(bGammaCorrect, true);
		const FGeometry RootGeometry = FGeometry::MakeRoot(FVector2D(1920.0f, 1080.0f), FSlateLayoutTransform());
		for (int32 Warmup = 0; Warmup < 3; ++Warmup)
		{
			if (WarmupDeltaSeconds > 0.0f)
			{
				SlateWidget->Tick(RootGeometry, static_cast<double>(Warmup + 1) * WarmupDeltaSeconds, WarmupDeltaSeconds);
			}
			Renderer.DrawWidget(SlateWidget, FVector2D(1920.0f, 1080.0f));
			FlushRenderingCommands();
			FAssetCompilingManager::Get().FinishAllCompilation();
			if (GShaderCompilingManager)
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
		}
		const FVector2D DrawSize(1920.0f, 1080.0f);
		UTextureRenderTarget2D* RenderTarget = FWidgetRenderer::CreateTargetFor(DrawSize, TF_Bilinear, false);
		if (!RenderTarget)
		{
			return;
		}

		// Keep the output target linear when Slate has already applied the display transfer function.
		Renderer.DrawWidget(RenderTarget, SlateWidget, DrawSize, 0.0f);
		FlushRenderingCommands();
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
	TestEqual(TEXT("Activated startup screen is hit-testable Visible for click-to-start"),
		StartupWidget->GetVisibility(), ESlateVisibility::Visible);
	TestTrue(TEXT("Startup screen supports keyboard focus"), StartupWidget->IsFocusable());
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
	TestTrue(TEXT("MainMenu plays entrance animation on activation"), MainMenu->IsAnyAnimationPlaying());
	ArenaFrontEndMenuTests::CapturePreviewIfRendering(MainMenu, TEXT("mainmenu-default.png"), 0.25f);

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

	// Verify shared and faction palette colors on cards, flowing glass background, brand title, and dual faction bar.
	const FArenaSharedPalette SharedPalette = UArenaUIColorLibrary::GetSharedPalette();
	const FLinearColor Team1Primary = UArenaUIColorLibrary::GetTeamColor(1, EArenaFactionColorRole::Primary);
	const FLinearColor Team2Primary = UArenaUIColorLibrary::GetTeamColor(2, EArenaFactionColorRole::Primary);

	if (UImage* BgImage = Cast<UImage>(MainMenu->GetWidgetFromName(TEXT("BackgroundImage"))))
	{
		UMaterialInstanceDynamic* Mid = BgImage->GetDynamicMaterial();
		if (TestNotNull(TEXT("MainMenu BackgroundImage dynamic material exists"), Mid))
		{
			FLinearColor ColorValue = FLinearColor::Transparent;
			TestTrue(TEXT("MainMenu BackgroundImage BackgroundColor matches Shared.Background"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("BackgroundColor")), ColorValue)
				&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, SharedPalette.Background));
			TestTrue(TEXT("MainMenu BackgroundImage Team1PrimaryColor matches Team 1 Orange Primary"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team1PrimaryColor")), ColorValue)
				&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team1Primary));
			TestTrue(TEXT("MainMenu BackgroundImage Team2PrimaryColor matches Team 2 Cyan Primary"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team2PrimaryColor")), ColorValue)
				&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team2Primary));

			Mid->SetScalarParameterValue(TEXT("TimeOffset"), 1.8f);
			ArenaFrontEndMenuTests::CapturePreviewIfRendering(MainMenu, TEXT("mainmenu-flow.png"));
			Mid->SetScalarParameterValue(TEXT("TimeOffset"), 0.0f);
		}
	}
	else
	{
		AddError(TEXT("BackgroundImage widget missing from W_MainMenu"));
	}

	if (UUserWidget* BrandTitle = Cast<UUserWidget>(MainMenu->GetWidgetFromName(TEXT("BrandTitleWidget"))))
	{
		if (UImage* ClashBar = Cast<UImage>(BrandTitle->GetWidgetFromName(TEXT("ClashBarImage"))))
		{
			UMaterialInstanceDynamic* Mid = ClashBar->GetDynamicMaterial();
			if (TestNotNull(TEXT("MainMenu BrandTitle ClashBarImage dynamic material exists"), Mid))
			{
				FLinearColor ColorValue = FLinearColor::Transparent;
				TestTrue(TEXT("MainMenu BrandTitle ClashBarImage Team1Color matches Team 1 Orange Primary"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team1Color")), ColorValue)
					&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team1Primary));
				TestTrue(TEXT("MainMenu BrandTitle ClashBarImage Team2Color matches Team 2 Cyan Primary"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team2Color")), ColorValue)
					&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team2Primary));
			}
		}
		else
		{
			AddError(TEXT("ClashBarImage missing from MainMenu BrandTitleWidget"));
		}
	}
	else
	{
		AddError(TEXT("BrandTitleWidget missing from W_MainMenu"));
	}

	// Verify QuitGameButton uses the Alert / Destructive style driven by Shared.Critical (never Team 1 Orange).
	if (QuitBlade)
	{
		if (UImage* QuitFrame = Cast<UImage>(QuitBlade->GetWidgetFromName(TEXT("FrameImage"))))
		{
			if (UMaterialInstanceDynamic* Mid = QuitFrame->GetDynamicMaterial())
			{
				FLinearColor ColorValue = FLinearColor::Transparent;
				TestTrue(TEXT("QuitGameButton OuterRailColor uses Shared.Critical"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("OuterRailColor")), ColorValue)
					&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, SharedPalette.Critical));
				TestFalse(TEXT("QuitGameButton OuterRailColor is not Team 1 Orange Primary"),
					ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team1Primary));
				TestTrue(TEXT("QuitGameButton LeftFilamentColor uses Shared.Critical"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("LeftFilamentColor")), ColorValue)
					&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, SharedPalette.Critical));
				TestTrue(TEXT("QuitGameButton RightFilamentColor uses Shared.Critical"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("RightFilamentColor")), ColorValue)
					&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, SharedPalette.Critical));
			}
		}
	}

	// Capture focused/active CTA visual state on QuickplayButton (double-track Cyber Rail + symmetric dual filaments).
	if (UArenaMenuNavButton* QuickBlade = Cast<UArenaMenuNavButton>(MainMenu->GetWidgetFromName(TEXT("QuickplayButton"))))
	{
		QuickBlade->SetIsSelectable(true);
		QuickBlade->SetIsSelected(true, false);
		ArenaFrontEndMenuTests::CapturePreviewIfRendering(MainMenu, TEXT("mainmenu-focused.png"));
		if (UImage* QuickFrame = Cast<UImage>(QuickBlade->GetWidgetFromName(TEXT("FrameImage"))))
		{
			if (UMaterialInstanceDynamic* Mid = QuickFrame->GetDynamicMaterial())
			{
				FLinearColor ColorValue = FLinearColor::Transparent;
				float RevealValue = 0.0f;
				TestTrue(TEXT("Focused QuickplayButton OuterRailColor uses Shared.Text"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("OuterRailColor")), ColorValue)
					&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, SharedPalette.Text));
				TestTrue(TEXT("Focused QuickplayButton LeftFilamentColor matches Team 1 Orange Primary"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("LeftFilamentColor")), ColorValue)
					&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team1Primary));
				TestTrue(TEXT("Focused QuickplayButton RightFilamentColor matches Team 2 Cyan Primary"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("RightFilamentColor")), ColorValue)
					&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team2Primary));
				TestTrue(TEXT("Focused QuickplayButton FilamentReveal is active"),
					Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("FilamentReveal")), RevealValue)
					&& RevealValue > 0.9f);
			}
		}
		QuickBlade->SetIsSelected(false, false);
		QuickBlade->SetIsSelectable(false);

		if (UWidget* ActionPrompt = QuickBlade->GetWidgetFromName(TEXT("InputActionWidget")))
		{
			TestEqual(TEXT("InputActionWidget stays collapsed on PC (MouseAndKeyboard)"),
				ActionPrompt->GetVisibility(), ESlateVisibility::Collapsed);
		}

		// Verify mouse focus never sticks a button in focused state, while keyboard/gamepad navigation focus does.
		TSharedRef<SWidget> QuickSlate = QuickBlade->TakeWidget();
		FArrangedChildren Arranged(EVisibility::Visible);
		Arranged.AddWidget(FArrangedWidget(QuickSlate, FGeometry()));
		const FWidgetPath FocusedPath(nullptr, Arranged);
		const FWeakWidgetPath EmptyWeakPath;
		const FWidgetPath EmptyPath;

		QuickSlate->OnFocusChanging(EmptyWeakPath, FocusedPath, FFocusEvent(EFocusCause::Mouse, 0));
		TestFalse(TEXT("Mouse click focus does not stick HasFocusPath"), QuickBlade->GetHasFocusPath());

		QuickSlate->OnFocusChanging(EmptyWeakPath, FocusedPath, FFocusEvent(EFocusCause::Navigation, 0));
		TestTrue(TEXT("Directional navigation activates HasFocusPath"), QuickBlade->GetHasFocusPath());

		const FWeakWidgetPath FocusedWeakPath(FocusedPath);
		QuickSlate->OnFocusChanging(FocusedWeakPath, EmptyPath, FFocusEvent(EFocusCause::Navigation, 0));
		TestFalse(TEXT("Removing focus clears HasFocusPath"), QuickBlade->GetHasFocusPath());
	}

	// Verify streamlined MainMenu removed the bottom-left playlist card and heavy corner card frames.
	for (const TCHAR* RemovedWidgetName : {
		TEXT("PlaylistCornerSizeBox"),
		TEXT("PlaylistCardFrame"),
		TEXT("Team1BarImage"),
		TEXT("Team2BarImage"),
		TEXT("ProfileCardFrame"),
		TEXT("LinkCardFrame"),
		TEXT("TopEyebrowText") })
	{
		TestNull(FString::Printf(TEXT("%s is removed from streamlined W_MainMenu"), RemovedWidgetName),
			MainMenu->GetWidgetFromName(RemovedWidgetName));
	}

	// Verify minimal borderless corner readouts remain present and palette-driven.
	if (UTextBlock* ProfileName = Cast<UTextBlock>(MainMenu->GetWidgetFromName(TEXT("ProfileNameText"))))
	{
		TestFalse(TEXT("ProfileNameText displays operator name"), ProfileName->GetText().IsEmpty());
		TestTrue(TEXT("ProfileNameText uses Shared.Text"),
			ArenaFrontEndMenuTests::CheckColorClose(ProfileName->GetColorAndOpacity().GetSpecifiedColor(), SharedPalette.Text));
	}
	else
	{
		AddError(TEXT("ProfileNameText missing from W_MainMenu"));
	}

	if (UTextBlock* ProfileStatus = Cast<UTextBlock>(MainMenu->GetWidgetFromName(TEXT("ProfileStatusBadgeText"))))
	{
		TestFalse(TEXT("ProfileStatusBadgeText displays online status"), ProfileStatus->GetText().IsEmpty());
	}
	else
	{
		AddError(TEXT("ProfileStatusBadgeText missing from W_MainMenu"));
	}

	if (UTextBlock* LinkDetail = Cast<UTextBlock>(MainMenu->GetWidgetFromName(TEXT("LinkDetailText"))))
	{
		TestFalse(TEXT("LinkDetailText displays system status"), LinkDetail->GetText().IsEmpty());
		TestTrue(TEXT("LinkDetailText uses Shared.Text"),
			ArenaFrontEndMenuTests::CheckColorClose(LinkDetail->GetColorAndOpacity().GetSpecifiedColor(), SharedPalette.Text));
	}
	else
	{
		AddError(TEXT("LinkDetailText missing from W_MainMenu"));
	}

	if (UTextBlock* BuildInfo = Cast<UTextBlock>(MainMenu->GetWidgetFromName(TEXT("BuildInfoText"))))
	{
		TestFalse(TEXT("BuildInfoText displays build info"), BuildInfo->GetText().IsEmpty());
		TestTrue(TEXT("BuildInfoText uses Shared.TextMuted"),
			ArenaFrontEndMenuTests::CheckColorClose(BuildInfo->GetColorAndOpacity().GetSpecifiedColor(), SharedPalette.TextMuted));
	}
	else
	{
		AddError(TEXT("BuildInfoText missing from W_MainMenu"));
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaConfirmationDialogLifecycleTest, "Arena.UI.FrontEnd.ConfirmationDialogLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaConfirmationDialogLifecycleTest::RunTest(const FString& Parameters)
{
	ArenaFrontEndMenuTests::FMenuTestContext Context;
	if (!TestTrue(TEXT("Test context initialized"), Context.Initialize()))
	{
		return false;
	}
	ON_SCOPE_EXIT { Context.Shutdown(); };

	UClass* DialogClass = LoadClass<UArenaConfirmationScreen>(nullptr, TEXT("/Game/UI/Foundation/Dialogs/W_ConfirmationDefault.W_ConfirmationDefault_C"));
	if (!TestNotNull(TEXT("W_ConfirmationDefault class loaded"), DialogClass))
	{
		return false;
	}

	UArenaConfirmationScreen* Dialog = CreateWidget<UArenaConfirmationScreen>(Context.PlayerController, DialogClass);
	if (!TestNotNull(TEXT("W_ConfirmationDefault instance created"), Dialog))
	{
		return false;
	}

	UCommonGameDialogDescriptor* Descriptor = UCommonGameDialogDescriptor::CreateConfirmationYesNo(
		FText::FromString(TEXT("QUIT GAME")),
		FText::FromString(TEXT("Disconnect from the terminal and exit to desktop?")));
	Dialog->SetupDialog(Descriptor, FCommonMessagingResultDelegate());
	Dialog->ActivateWidget();

	const FArenaSharedPalette SharedPalette = UArenaUIColorLibrary::GetSharedPalette();
	const FLinearColor Team1Primary = UArenaUIColorLibrary::GetTeamColor(1, EArenaFactionColorRole::Primary);
	const FLinearColor Team2Primary = UArenaUIColorLibrary::GetTeamColor(2, EArenaFactionColorRole::Primary);

	UDynamicEntryBox* ButtonBox = Cast<UDynamicEntryBox>(Dialog->GetWidgetFromName(TEXT("EntryBox_Buttons")));
	if (TestNotNull(TEXT("EntryBox_Buttons present in W_ConfirmationDefault"), ButtonBox))
	{
		const TArray<UUserWidget*>& Entries = ButtonBox->GetAllEntries();
		TestEqual(TEXT("Yes/No confirmation creates 2 buttons"), Entries.Num(), 2);

		UArenaMenuNavButton* YesButton = Entries.IsValidIndex(0) ? Cast<UArenaMenuNavButton>(Entries[0]) : nullptr;
		UArenaMenuNavButton* NoButton = Entries.IsValidIndex(1) ? Cast<UArenaMenuNavButton>(Entries[1]) : nullptr;
		TestNotNull(TEXT("YES reuses W_ArenaMenuNavBlade (UArenaMenuNavButton)"), YesButton);
		TestNotNull(TEXT("NO reuses W_ArenaMenuNavBlade (UArenaMenuNavButton)"), NoButton);

		if (YesButton)
		{
			TestTrue(TEXT("YES button is flagged destructive for alert styling"), YesButton->GetIsDestructive());
			if (UImage* YesFrame = Cast<UImage>(YesButton->GetWidgetFromName(TEXT("FrameImage"))))
			{
				if (UMaterialInstanceDynamic* Mid = YesFrame->GetDynamicMaterial())
				{
					FLinearColor ColorValue = FLinearColor::Transparent;
					TestTrue(TEXT("YES OuterRailColor uses Shared.Critical"),
						Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("OuterRailColor")), ColorValue)
						&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, SharedPalette.Critical));
					TestTrue(TEXT("YES LeftFilamentColor uses Shared.Critical"),
						Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("LeftFilamentColor")), ColorValue)
						&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, SharedPalette.Critical));
				}
			}
		}

		if (NoButton)
		{
			TestFalse(TEXT("NO button is standard non-destructive"), NoButton->GetIsDestructive());
			TestEqual(TEXT("Default focus target prefers safe NO button"), Dialog->GetDesiredFocusTarget(), Cast<UWidget>(NoButton));
			if (UImage* NoFrame = Cast<UImage>(NoButton->GetWidgetFromName(TEXT("FrameImage"))))
			{
				if (UMaterialInstanceDynamic* Mid = NoFrame->GetDynamicMaterial())
				{
					FLinearColor ColorValue = FLinearColor::Transparent;
					TestTrue(TEXT("NO LeftFilamentColor uses Team 1 Orange Primary"),
						Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("LeftFilamentColor")), ColorValue)
						&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team1Primary));
					TestTrue(TEXT("NO RightFilamentColor uses Team 2 Cyan Primary"),
						Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("RightFilamentColor")), ColorValue)
						&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team2Primary));
				}
			}

			// Highlight NO button to capture focused preview over the main menu backdrop.
			NoButton->SetIsSelectable(true);
			NoButton->SetIsSelected(true, false);
		}
	}

	if (UImage* Vignette = Cast<UImage>(Dialog->GetWidgetFromName(TEXT("DarkVignetteImage"))))
	{
		if (UMaterialInstanceDynamic* Mid = Vignette->GetDynamicMaterial())
		{
			FLinearColor BgValue = FLinearColor::Transparent;
			TestTrue(TEXT("DarkVignetteImage BackgroundColor matches Shared.Background"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("BackgroundColor")), BgValue)
				&& ArenaFrontEndMenuTests::CheckColorClose(BgValue, SharedPalette.Background));
		}
	}
	else
	{
		AddError(TEXT("DarkVignetteImage missing from W_ConfirmationDefault"));
	}

	// Render composite preview (W_MainMenu behind W_ConfirmationDefault) for visual inspection.
	if (UClass* MenuClass = LoadClass<UArenaMainMenuWidget>(nullptr, TEXT("/Game/UI/Menu/W_MainMenu.W_MainMenu_C")))
	{
		if (UArenaMainMenuWidget* MainMenu = CreateWidget<UArenaMainMenuWidget>(Context.PlayerController, MenuClass))
		{
			MainMenu->ActivateWidget();
			if (UOverlay* MenuRoot = Cast<UOverlay>(MainMenu->GetWidgetFromName(TEXT("RootOverlay"))))
			{
				if (UOverlaySlot* DialogSlot = MenuRoot->AddChildToOverlay(Dialog))
				{
					DialogSlot->SetHorizontalAlignment(HAlign_Fill);
					DialogSlot->SetVerticalAlignment(VAlign_Fill);
				}
				ArenaFrontEndMenuTests::CapturePreviewIfRendering(MainMenu, TEXT("confirm-quit-default.png"));
				Dialog->RemoveFromParent();
			}
			MainMenu->DeactivateWidget();
		}
	}

	Dialog->DeactivateWidget();
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaBoundActionButtonVisualsTest, "Arena.UI.FrontEnd.BoundActionButtonVisuals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaBoundActionButtonVisualsTest::RunTest(const FString& Parameters)
{
	ArenaFrontEndMenuTests::FMenuTestContext Context;
	if (!TestTrue(TEXT("Test context initialized"), Context.Initialize()))
	{
		return false;
	}
	ON_SCOPE_EXIT { Context.Shutdown(); };

	UClass* ActionButtonClass = LoadClass<UCommonButtonBase>(nullptr, TEXT("/Game/UI/Foundation/Widgets/BottomBar/W_BoundActionButton.W_BoundActionButton_C"));
	if (!TestNotNull(TEXT("W_BoundActionButton class loaded"), ActionButtonClass))
	{
		return false;
	}

	UCommonButtonBase* DefaultBtn = CreateWidget<UCommonButtonBase>(Context.PlayerController, ActionButtonClass);
	UCommonButtonBase* HoveredBtn = CreateWidget<UCommonButtonBase>(Context.PlayerController, ActionButtonClass);
	if (!TestNotNull(TEXT("Default W_BoundActionButton created"), DefaultBtn)
		|| !TestNotNull(TEXT("Hovered W_BoundActionButton created"), HoveredBtn))
	{
		return false;
	}

	DefaultBtn->TakeWidget();
	HoveredBtn->TakeWidget();

	const FArenaSharedPalette SharedPalette = UArenaUIColorLibrary::GetSharedPalette();
	const FLinearColor Team1Primary = UArenaUIColorLibrary::GetTeamColor(1, EArenaFactionColorRole::Primary);
	const FLinearColor Team2Primary = UArenaUIColorLibrary::GetTeamColor(2, EArenaFactionColorRole::Primary);

	if (UBorder* ButtonBorder = Cast<UBorder>(DefaultBtn->GetWidgetFromName(TEXT("ButtonBorder"))))
	{
		TestEqual(TEXT("ButtonBorder stays frameless (NoDrawType)"), ButtonBorder->Background.DrawAs, ESlateBrushDrawType::NoDrawType);
	}
	else
	{
		AddError(TEXT("ButtonBorder missing from W_BoundActionButton"));
	}

	if (UImage* HoverPrompt = Cast<UImage>(DefaultBtn->GetWidgetFromName(TEXT("HoverPromptImage"))))
	{
		TestTrue(TEXT("Default HoverPromptImage starts hidden (opacity 0)"), FMath::IsNearlyZero(HoverPrompt->GetRenderOpacity(), 0.01f));
		if (UMaterialInstanceDynamic* Mid = HoverPrompt->GetDynamicMaterial())
		{
			FLinearColor ColorValue = FLinearColor::Transparent;
			float FlowSpeed = 0.0f;
			TestTrue(TEXT("HoverPromptImage Team1Color matches Team 1 Orange Primary"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team1Color")), ColorValue)
				&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team1Primary));
			TestTrue(TEXT("HoverPromptImage Team2Color matches Team 2 Cyan Primary"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team2Color")), ColorValue)
				&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team2Primary));
			TestTrue(TEXT("HoverPromptImage FlowSpeed is active for bottom light flow"),
				Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("FlowSpeed")), FlowSpeed)
				&& FlowSpeed > 0.1f);
		}
	}
	else
	{
		AddError(TEXT("HoverPromptImage missing from W_BoundActionButton"));
	}

	URetainerBox* KeycapRetainer = Cast<URetainerBox>(DefaultBtn->GetWidgetFromName(TEXT("KeycapRetainer")));
	TestNotNull(TEXT("KeycapRetainer present in W_BoundActionButton"), KeycapRetainer);

	if (UTextBlock* Label = Cast<UTextBlock>(DefaultBtn->GetWidgetFromName(TEXT("Text_ActionName"))))
	{
		TestTrue(TEXT("Text_ActionName uses Shared.Text"),
			ArenaFrontEndMenuTests::CheckColorClose(Label->GetColorAndOpacity().GetSpecifiedColor(), SharedPalette.Text));
	}
	else
	{
		AddError(TEXT("Text_ActionName missing from W_BoundActionButton"));
	}

	// Configure real Escape Back action so we can visually inspect both Default & Flowing Hover over the arena floor.
	FDataTableRowHandle BackHandle;
	if (UDataTable* UniversalActions = LoadObject<UDataTable>(nullptr, TEXT("/Game/UI/DT_UniversalActions.DT_UniversalActions")))
	{
		BackHandle.DataTable = UniversalActions;
		BackHandle.RowName = FName(TEXT("DefaultBack"));
	}

	if (UClass* MenuClass = LoadClass<UArenaMainMenuWidget>(nullptr, TEXT("/Game/UI/Menu/W_MainMenu.W_MainMenu_C")))
	{
		if (UArenaMainMenuWidget* MainMenu = CreateWidget<UArenaMainMenuWidget>(Context.PlayerController, MenuClass))
		{
			MainMenu->ActivateWidget();
			if (UOverlay* MenuRoot = Cast<UOverlay>(MainMenu->GetWidgetFromName(TEXT("RootOverlay"))))
			{
				UHorizontalBox* ShowcaseRow = NewObject<UHorizontalBox>(MainMenu);
				if (UHorizontalBoxSlot* S1 = ShowcaseRow->AddChildToHorizontalBox(DefaultBtn))
				{
					S1->SetPadding(FMargin(0.0f, 0.0f, 36.0f, 0.0f));
					S1->SetVerticalAlignment(VAlign_Center);
				}
				if (UHorizontalBoxSlot* S2 = ShowcaseRow->AddChildToHorizontalBox(HoveredBtn))
				{
					S2->SetVerticalAlignment(VAlign_Center);
				}
				if (UOverlaySlot* RowSlot = MenuRoot->AddChildToOverlay(ShowcaseRow))
				{
					RowSlot->SetHorizontalAlignment(HAlign_Left);
					RowSlot->SetVerticalAlignment(VAlign_Bottom);
					RowSlot->SetPadding(FMargin(48.0f, 0.0f, 0.0f, 44.0f));
				}

				// Render inside a live FWidgetRenderer so Construct + SRetainerWidget MID stay active across preview captures.
				if (FApp::CanEverRender())
				{
					FAssetCompilingManager::Get().FinishAllCompilation();
					if (GShaderCompilingManager)
					{
						GShaderCompilingManager->FinishAllCompilation();
					}

					TSharedRef<SWidget> MainMenuSlate = MainMenu->TakeWidget();
					FWidgetRenderer Renderer(false, true);
					const FGeometry RootGeometry = FGeometry::MakeRoot(FVector2D(1920.0f, 1080.0f), FSlateLayoutTransform());
					for (int32 Warmup = 0; Warmup < 3; ++Warmup)
					{
						MainMenuSlate->Tick(RootGeometry, static_cast<double>(Warmup + 1) * 0.25, 0.25f);
						Renderer.DrawWidget(MainMenuSlate, FVector2D(1920.0f, 1080.0f));
						FlushRenderingCommands();
						FAssetCompilingManager::Get().FinishAllCompilation();
						if (GShaderCompilingManager)
						{
							GShaderCompilingManager->FinishAllCompilation();
						}
					}

					if (KeycapRetainer)
					{
						TestNotNull(TEXT("KeycapRetainer creates M_UI_CaliperKeycap effect MID while rendered"), KeycapRetainer->GetEffectMaterial());
					}

					if (!BackHandle.IsNull())
					{
						if (UCommonActionWidget* ActDef = Cast<UCommonActionWidget>(DefaultBtn->GetWidgetFromName(TEXT("InputActionWidget"))))
						{
							ActDef->SetInputAction(BackHandle);
						}
						if (UCommonActionWidget* ActHov = Cast<UCommonActionWidget>(HoveredBtn->GetWidgetFromName(TEXT("InputActionWidget"))))
						{
							ActHov->SetInputAction(BackHandle);
						}
					}
					if (UTextBlock* DefLabel = Cast<UTextBlock>(DefaultBtn->GetWidgetFromName(TEXT("Text_ActionName"))))
					{
						DefLabel->SetText(FText::FromString(TEXT("BACK")));
					}
					if (UTextBlock* HovLabel = Cast<UTextBlock>(HoveredBtn->GetWidgetFromName(TEXT("Text_ActionName"))))
					{
						HovLabel->SetText(FText::FromString(TEXT("BACK")));
						HovLabel->SetRenderOpacity(1.0f);
					}
					UMaterialInstanceDynamic* HoverMid = nullptr;
					if (UImage* HoverImg = Cast<UImage>(HoveredBtn->GetWidgetFromName(TEXT("HoverPromptImage"))))
					{
						HoverImg->SetRenderOpacity(1.0f);
						HoverMid = HoverImg->GetDynamicMaterial();
					}
					if (UImage* KeyHoverImg = Cast<UImage>(HoveredBtn->GetWidgetFromName(TEXT("KeycapHoverOverlay"))))
					{
						KeyHoverImg->SetRenderOpacity(1.0f);
					}

					auto SaveRT = [&](const FString& FileName)
					{
						for (int32 Pass = 0; Pass < 2; ++Pass)
						{
							++GFrameCounter;
							if (URetainerBox* DefRet = Cast<URetainerBox>(DefaultBtn->GetWidgetFromName(TEXT("KeycapRetainer"))))
							{
								DefRet->RequestRender();
							}
							if (URetainerBox* HovRet = Cast<URetainerBox>(HoveredBtn->GetWidgetFromName(TEXT("KeycapRetainer"))))
							{
								HovRet->RequestRender();
							}
							MainMenuSlate->Tick(RootGeometry, 1.0 + Pass * 0.05, 0.05f);
							Renderer.DrawWidget(MainMenuSlate, FVector2D(1920.0f, 1080.0f));
							FlushRenderingCommands();
							FAssetCompilingManager::Get().FinishAllCompilation();
							if (GShaderCompilingManager)
							{
								GShaderCompilingManager->FinishAllCompilation();
							}
						}
						++GFrameCounter;
						UTextureRenderTarget2D* RT = Renderer.DrawWidget(MainMenuSlate, FVector2D(1920.0f, 1080.0f));
						FlushRenderingCommands();
						if (RT)
						{
							FBufferArchive PngBytes;
							if (FImageUtils::ExportRenderTarget2DAsPNG(RT, PngBytes))
							{
								const FString OutPath = FPaths::ProjectSavedDir() / TEXT("FrontEndPreview") / FileName;
								FFileHelper::SaveArrayToFile(PngBytes, *OutPath);
							}
						}
					};

					SaveRT(TEXT("bound-action-preview.png"));
					if (HoverMid)
					{
						HoverMid->SetScalarParameterValue(TEXT("TimeOffset"), 0.55f);
						SaveRT(TEXT("bound-action-preview-flow.png"));
					}
				}
				ShowcaseRow->RemoveFromParent();
			}
			MainMenu->DeactivateWidget();
		}
	}

	return !HasAnyErrors();
}

#if COMMONUSER_OSSV1
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSessionBrowserTest, "Arena.UI.FrontEnd.SessionBrowser",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaSessionBrowserTest::RunTest(const FString& Parameters)
{
	ArenaFrontEndMenuTests::FMenuTestContext Context;
	if (!TestTrue(TEXT("Browser context initialized"), Context.Initialize(true)))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	UClass* MenuClass = LoadClass<UArenaMainMenuWidget>(nullptr, TEXT("/Game/UI/Menu/W_MainMenu.W_MainMenu_C"));
	const FSoftClassProperty* BrowserProperty = FindFProperty<FSoftClassProperty>(MenuClass, TEXT("SessionBrowserScreenClass"));
	if (!TestNotNull(TEXT("Main menu exposes browser class"), BrowserProperty))
	{
		return false;
	}

	const FSoftObjectPtr BrowserPath = BrowserProperty->GetPropertyValue_InContainer(MenuClass->GetDefaultObject());
	UClass* BrowserClass = Cast<UClass>(BrowserPath.LoadSynchronous());
	if (!TestNotNull(TEXT("Browser class loads from the main menu"), BrowserClass))
	{
		return false;
	}

	UArenaActivatableWidget* Browser = CreateWidget<UArenaActivatableWidget>(Context.PlayerController, BrowserClass);
	if (!TestNotNull(TEXT("Browser created"), Browser))
	{
		return false;
	}

	const TSharedRef<SWidget> SlateBrowser = Browser->TakeWidget();
	UListView* List = Cast<UListView>(Browser->GetWidgetFromName(TEXT("ListView")));
	UEditableText* Search = Cast<UEditableText>(Browser->GetWidgetFromName(TEXT("SessionSearch")));
	FObjectProperty* SearchProperty = FindFProperty<FObjectProperty>(BrowserClass, TEXT("SearchRequest"));
	if (!TestNotNull(TEXT("List available"), List) || !TestNotNull(TEXT("Search available"), Search)
		|| !TestNotNull(TEXT("Search model available"), SearchProperty))
	{
		return false;
	}

	auto Button = [this, Browser](FName Name)
	{
		UCommonButtonBase* Result = Cast<UCommonButtonBase>(Browser->GetWidgetFromName(Name));
		TestNotNull(Name.ToString(), Result);
		return Result;
	};
	auto ReadText = [this, Browser](FName Name)
	{
		UTextBlock* Text = Cast<UTextBlock>(Browser->GetWidgetFromName(Name));
		return TestNotNull(Name.ToString(), Text) ? Text->GetText().ToString() : FString();
	};
	auto Click = [&Button](FName Name)
	{
		UCommonButtonBase* Action = Button(Name);
		Action->ProcessEvent(Action->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
	};
	const FName Actions[] = { TEXT("RefreshListAction"), TEXT("JoinSelectedAction"), TEXT("QuickJoinAction"),
		TEXT("HostRoomAction"), TEXT("AllTab"), TEXT("TdmTab"), TEXT("OpenTab"), TEXT("HideFullFilter"),
		TEXT("PublicFilter"), TEXT("PingFilter"), TEXT("JoinShortcutButton") };
	const FMulticastInlineDelegateProperty* ClickProperty = FindFProperty<FMulticastInlineDelegateProperty>(
		UCommonButtonBase::StaticClass(), TEXT("OnButtonBaseClicked"));
	if (!TestNotNull(TEXT("CommonButton exposes a Blueprint click delegate"), ClickProperty))
	{
		return false;
	}
	for (FName Name : Actions)
	{
		UCommonButtonBase* Action = Button(Name);
		if (!Action || !TestTrue(Name.ToString() + TEXT(" has a click handler"),
			ClickProperty->GetPropertyValue_InContainer(Action).IsBound()))
		{
			return false;
		}
	}

	UCommonBoundActionButton* JoinShortcut = Cast<UCommonBoundActionButton>(Browser->GetWidgetFromName(TEXT("JoinShortcutButton")));
	if (!TestNotNull(TEXT("Join shortcut uses the shared bound action control"), JoinShortcut))
	{
		return false;
	}

	// Supply model input to the actual filter bindings without completing an online request.
	UCommonSession_SearchSessionRequest* Request = NewObject<UCommonSession_SearchSessionRequest>(Browser);
	SearchProperty->SetObjectPropertyValue_InContainer(Browser, Request);
	auto AddRoom = [Request](const TCHAR* Title, const TCHAR* Mode, const TCHAR* Map, int32 Slots, int32 Ping, bool bPublic)
	{
		UCommonSession_SearchResult* Room = NewObject<UCommonSession_SearchResult>(Request);
		FOnlineSession& Session = Room->Result.Session;
		Session.OwningUserName = FString(TEXT("Host-")) + Title;
		Session.SessionSettings.NumPublicConnections = 6;
		Session.NumOpenPublicConnections = Slots;
		Session.SessionSettings.bShouldAdvertise = true;
		Session.SessionSettings.bAllowJoinViaPresenceFriendsOnly = !bPublic;
		Session.SessionSettings.Set(FName(TEXT("GAMEMODE")), FString(Title), EOnlineDataAdvertisementType::ViaOnlineService);
		Session.SessionSettings.Set(FName(TEXT("MAPNAME")), FString(Map), EOnlineDataAdvertisementType::ViaOnlineService);
		if (Mode)
		{
			Session.SessionSettings.Set(FName(TEXT("GAME_MODE")), FString(Mode), EOnlineDataAdvertisementType::ViaOnlineService);
		}
		Room->Result.PingInMs = Ping;
		Request->Results.Add(Room);
		return Room;
	};

	AddRoom(TEXT("ECHO CHAMBER"), TEXT("TDM"), TEXT("/Game/Maps/Nexus"), 2, 72, true);
	UCommonSession_SearchResult* Prime = AddRoom(TEXT("VECTOR PRIME"), TEXT("TDM"), TEXT("/Game/Maps/The Grid"), 3, 18, true);
	AddRoom(TEXT("NIGHT SHIFT"), nullptr, TEXT("/Game/Maps/Lobby"), 1, 24, true);
	AddRoom(TEXT("ZERO GRAVITY"), TEXT("FFA"), TEXT("Nexus"), 4, 32, true);
	UCommonSession_SearchResult* Full = AddRoom(TEXT("CIRCUIT BREAKERS"), TEXT("TDM"), TEXT("The Grid"), 0, 38, true);
	AddRoom(TEXT("AFTERGLOW"), TEXT("Team Deathmatch"), TEXT("Helix"), 5, 42, false);
	AddRoom(TEXT("OVERDRIVE"), TEXT("FFA"), TEXT("Sector 07"), 3, 60, true);
	AddRoom(TEXT("FINAL LAP"), TEXT("TDM"), TEXT("Helix"), 4, 9999, false);
	Click(TEXT("AllTab"));
	TestEqual(TEXT("All rooms"), List->GetNumItems(), 8);
	TestTrue(TEXT("Initial selection is the fastest room"), List->GetSelectedItem() == Prime);
	TestEqual(TEXT("Selected title"), ReadText(TEXT("SelectedRoomText")), FString(TEXT("VECTOR PRIME")));
	TestEqual(TEXT("Map short name"), ReadText(TEXT("BriefingMapName")), FString(TEXT("The Grid")));
	TestEqual(TEXT("Players from session"), ReadText(TEXT("BriefingPlayers")), FString(TEXT("3 / 6")));
	TestEqual(TEXT("Latency from session"), ReadText(TEXT("BriefingLatency")), FString(TEXT("18 ms")));
	TestTrue(TEXT("Can join an open room"), Button(TEXT("JoinSelectedAction"))->IsInteractionEnabled());
	TestTrue(TEXT("An open room exposes the footer shortcut"), JoinShortcut->IsVisible());
	ArenaFrontEndMenuTests::CapturePreviewIfRendering(Browser, TEXT("browser-rooms.png"), 0.0f, true);

	if (FApp::CanEverRender())
	{
		UUserWidget* Entry = List->GetEntryWidgetFromItem<UUserWidget>(Full);
		UCommonButtonBase* Row = Entry ? Cast<UCommonButtonBase>(Entry->GetWidgetFromName(TEXT("SessionButton"))) : nullptr;
		if (!TestNotNull(TEXT("Room row generated"), Row))
		{
			return false;
		}
		Row->ProcessEvent(Row->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
		TestTrue(TEXT("Clicking a row selects its session"), List->GetSelectedItem() == Full);
	}
	else
	{
		List->SetSelectedItem(Full);
	}
	TestEqual(TEXT("Full room is inspectable"), ReadText(TEXT("SelectedRoomText")), FString(TEXT("CIRCUIT BREAKERS")));
	TestFalse(TEXT("Full room cannot be joined"), Button(TEXT("JoinSelectedAction"))->IsInteractionEnabled());
	TestFalse(TEXT("A full room hides the footer shortcut"), JoinShortcut->IsVisible());
	Click(TEXT("TdmTab"));
	TestEqual(TEXT("Includes long mode name and legacy lobby"), List->GetNumItems(), 6);
	TestTrue(TEXT("Retains matching selection"), List->GetSelectedItem() == Full);
	Click(TEXT("OpenTab"));
	TestEqual(TEXT("Open slots excludes full"), List->GetNumItems(), 7);
	TestTrue(TEXT("Selection follows the filtered list"), List->GetSelectedItem() == Prime);
	Click(TEXT("AllTab"));
	Click(TEXT("HideFullFilter"));
	TestEqual(TEXT("Hide full"), List->GetNumItems(), 7);
	Click(TEXT("PublicFilter"));
	TestEqual(TEXT("Friends only excluded"), List->GetNumItems(), 5);
	Click(TEXT("PingFilter"));
	TestEqual(TEXT("Strict latency cutoff"), List->GetNumItems(), 3);
	UTextBlock* TdmLabel = Cast<UTextBlock>(Button(TEXT("TdmTab"))->GetWidgetFromName(TEXT("TitleText")));
	if (TestNotNull(TEXT("TDM tab exposes the shared label"), TdmLabel))
	{
		TestTrue(TEXT("Tab count follows filters"), TdmLabel->GetText().ToString().Contains(TEXT("(2)")));
	}
	TestTrue(TEXT("Filters reflect their selected state"), Button(TEXT("PingFilter"))->GetSelected());
	const TSharedRef<SEditableText> SlateSearch = StaticCastSharedRef<SEditableText>(Search->TakeWidget());
	SlateSearch->SetText(FText::FromString(TEXT("  ffa ")));
	TestEqual(TEXT("Search mode"), List->GetNumItems(), 1);
	TestEqual(TEXT("Search selection"), ReadText(TEXT("SelectedRoomText")), FString(TEXT("ZERO GRAVITY")));
	SlateSearch->SetText(FText::FromString(TEXT("host-night")));
	TestEqual(TEXT("Search host"), List->GetNumItems(), 1);
	SlateSearch->SetText(FText::FromString(TEXT("nexus")));
	TestEqual(TEXT("Search arena"), List->GetNumItems(), 1);
	SlateSearch->SetText(FText::FromString(TEXT("no-match")));
	TestEqual(TEXT("Empty results"), List->GetNumItems(), 0);
	TestFalse(TEXT("Empty results cannot join"), Button(TEXT("JoinSelectedAction"))->IsInteractionEnabled());
	TestEqual(TEXT("Empty selection clears metrics"), ReadText(TEXT("BriefingPlayers")), FString(TEXT("—")));
	ArenaFrontEndMenuTests::CapturePreviewIfRendering(Browser, TEXT("browser-empty.png"), 0.0f, true);
	SlateSearch->SetText(FText::GetEmpty());
	TestEqual(TEXT("Clearing the query restores filtered rooms"), List->GetNumItems(), 3);
	return !HasAnyErrors();
}
#endif

#endif
