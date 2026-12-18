// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/WidgetAnimation.h"
#include "AssetCompilingManager.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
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
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Input/CommonBoundActionButton.h"
#include "Input/Events.h"
#include "Layout/ArrangedChildren.h"
#include "Layout/WidgetPath.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Messaging/CommonGameDialog.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "RenderingThread.h"
#include "Serialization/BufferArchive.h"
#include "ShaderCompiler.h"
#include "Slate/WidgetRenderer.h"
#include "UI/ArenaConfirmationScreen.h"
#include "UI/ArenaMainMenuWidget.h"
#include "UI/ArenaMenuNavButton.h"
#include "UI/ArenaSessionBrowserDebugCommands.h"
#include "UI/ArenaStartupWidget.h"
#include "UI/ArenaTabButtonBase.h"
#include "UI/ArenaUIColorLibrary.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/SWidget.h"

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

	// CapturePreviewIfRendering waits for all shaders, which would hide a missing first-frame background.
	UImage* BgImage = Cast<UImage>(MainMenu->GetWidgetFromName(TEXT("BackgroundImage")));
	if (TestNotNull(TEXT("BackgroundImage widget exists in W_MainMenu"), BgImage) && FApp::CanEverRender())
	{
		const UMaterialInterface* BrushMaterial = Cast<UMaterialInterface>(BgImage->GetBrush().GetResourceObject());
		const UMaterial* BaseMaterial = BrushMaterial ? BrushMaterial->GetMaterial() : nullptr;
		if (TestNotNull(TEXT("MainMenu background has a material before first paint"), BaseMaterial))
		{
			TestTrue(TEXT("MainMenu background shaders are ready before first paint"), BaseMaterial->IsComplete());
		}
	}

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

	if (BgImage)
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaNavBladeHoverTest, "Arena.UI.FrontEnd.NavBladeHover",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaNavBladeHoverTest::RunTest(const FString& Parameters)
{
	ArenaFrontEndMenuTests::FMenuTestContext Context;
	ON_SCOPE_EXIT { Context.Shutdown(); };
	if (!TestTrue(TEXT("Test context initialized"), Context.Initialize()))
	{
		return false;
	}

	UWidgetBlueprintGeneratedClass* BladeClass = Cast<UWidgetBlueprintGeneratedClass>(
		LoadClass<UArenaMenuNavButton>(nullptr, TEXT("/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaMenuNavBlade.W_ArenaMenuNavBlade_C")));
	if (!TestNotNull(TEXT("W_ArenaMenuNavBlade class loaded"), BladeClass))
	{
		return false;
	}

	// No owning menu, metadata or hover delegates should be required.
	UArenaMenuNavButton* First = CreateWidget<UArenaMenuNavButton>(Context.PlayerController, BladeClass);
	UArenaMenuNavButton* Second = CreateWidget<UArenaMenuNavButton>(Context.PlayerController, BladeClass);
	if (!TestNotNull(TEXT("First blade created"), First) || !TestNotNull(TEXT("Second blade created"), Second))
	{
		return false;
	}

	TSharedRef<SWidget> FirstSlate = First->TakeWidget();
	TSharedRef<SWidget> SecondSlate = Second->TakeWidget();
	auto FindAnimation = [BladeClass](FName Name) -> UWidgetAnimation*
	{
		for (UWidgetAnimation* Animation : BladeClass->Animations)
		{
			if (Animation && Animation->GetMovieScene() && Animation->GetMovieScene()->GetFName() == Name)
			{
				return Animation;
			}
		}
		return nullptr;
	};
	UWidgetAnimation* Hover = FindAnimation(TEXT("OnHovered"));
	UWidgetAnimation* Unhover = FindAnimation(TEXT("OnUnhovered"));
	if (!TestNotNull(TEXT("Blade owns the hover animation"), Hover) || !TestNotNull(TEXT("Blade owns the exit animation"), Unhover))
	{
		return false;
	}

	const FPointerEvent Pointer;
	TestFalse(TEXT("Construction leaves the blade idle"), First->IsAnyAnimationPlaying());
	FirstSlate->OnMouseEnter(First->GetCachedGeometry(), Pointer);
	TestTrue(TEXT("Pointer entry starts the blade's hover animation"),
		First->IsAnimationPlaying(Hover) && First->IsAnimationPlayingForward(Hover));
	TestFalse(TEXT("Another instance stays idle"), Second->IsAnyAnimationPlaying());

	FirstSlate->OnMouseLeave(Pointer);
	TestTrue(TEXT("Leaving mid-transition reverses the running animation"),
		First->IsAnimationPlaying(Hover) && !First->IsAnimationPlayingForward(Hover));
	FirstSlate->OnMouseEnter(First->GetCachedGeometry(), Pointer);
	TestTrue(TEXT("Re-entry resumes highlighting"), First->IsAnimationPlayingForward(Hover));
	First->SetBusy(true, FText::GetEmpty());
	First->FlushAnimations();
	TestFalse(TEXT("Busy interrupts the transition"), First->IsAnyAnimationPlaying());

	SecondSlate->OnMouseEnter(Second->GetCachedGeometry(), Pointer);
	TestTrue(TEXT("A separate blade still responds independently"), Second->IsAnimationPlaying(Hover));
	SecondSlate->OnMouseLeave(Pointer);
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

	UClass* NavBladeClass = LoadClass<UArenaMenuNavButton>(nullptr, TEXT("/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaMenuNavBlade.W_ArenaMenuNavBlade_C"));
	UClass* FilterButtonClass = LoadClass<UArenaButtonBase>(nullptr, TEXT("/Game/UI/Menu/Menu/W_SessionBrowserFilterButton.W_SessionBrowserFilterButton_C"));
	const FArenaSharedPalette SharedPalette = UArenaUIColorLibrary::GetSharedPalette();
	const FLinearColor Team1Primary = UArenaUIColorLibrary::GetTeamColor(1, EArenaFactionColorRole::Primary);
	const FLinearColor Team2Primary = UArenaUIColorLibrary::GetTeamColor(2, EArenaFactionColorRole::Primary);

	const FName NavBladeActions[] = { TEXT("RefreshListAction"), TEXT("JoinSelectedAction"), TEXT("QuickJoinAction"), TEXT("HostRoomAction") };
	for (FName Name : NavBladeActions)
	{
		UArenaMenuNavButton* Blade = Cast<UArenaMenuNavButton>(Browser->GetWidgetFromName(Name));
		if (TestNotNull(Name.ToString() + TEXT(" reuses UArenaMenuNavButton"), Blade) && NavBladeClass)
		{
			TestTrue(Name.ToString() + TEXT(" uses W_ArenaMenuNavBlade"), Blade->IsA(NavBladeClass));
			if (UImage* Frame = Cast<UImage>(Blade->GetWidgetFromName(TEXT("FrameImage"))))
			{
				if (UMaterialInstanceDynamic* Mid = Frame->GetDynamicMaterial())
				{
					FLinearColor ColorValue = FLinearColor::Transparent;
					TestTrue(Name.ToString() + TEXT(" LeftFilamentColor uses Team 1 Orange Primary"),
						Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("LeftFilamentColor")), ColorValue)
						&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team1Primary));
					TestTrue(Name.ToString() + TEXT(" RightFilamentColor uses Team 2 Cyan Primary"),
						Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("RightFilamentColor")), ColorValue)
						&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team2Primary));
				}
			}
		}
	}

	const FName TabControls[] = { TEXT("AllTab"), TEXT("TdmTab"), TEXT("OpenTab"), TEXT("HideFullFilter"), TEXT("PublicFilter"), TEXT("PingFilter") };
	for (int32 Index = 0; Index < UE_ARRAY_COUNT(TabControls); ++Index)
	{
		const FName Name = TabControls[Index];
		const bool bExpectCheckbox = Index >= 3;
		UArenaButtonBase* Control = Cast<UArenaButtonBase>(Browser->GetWidgetFromName(Name));
		if (TestNotNull(Name.ToString() + TEXT(" uses UArenaButtonBase"), Control) && FilterButtonClass)
		{
			TestTrue(Name.ToString() + TEXT(" uses dedicated W_SessionBrowserFilterButton"), Control->IsA(FilterButtonClass));
			TestNull(Name.ToString() + TEXT(" omits InputActionWidget so clicking never shows a keycap prompt"),
				Control->GetWidgetFromName(TEXT("InputActionWidget")));
			if (bExpectCheckbox)
			{
				TestEqual(Name.ToString() + TEXT(" remains visible"), Control->GetVisibility(), ESlateVisibility::Visible);
			}
			else
			{
				TestEqual(Name.ToString() + TEXT(" is collapsed while only one mode is active"), Control->GetVisibility(), ESlateVisibility::Collapsed);
			}
			if (UImage* Frame = Cast<UImage>(Control->GetWidgetFromName(TEXT("FrameImage"))))
			{
				if (UMaterialInstanceDynamic* Mid = Frame->GetDynamicMaterial())
				{
					FLinearColor ColorValue = FLinearColor::Transparent;
					TestTrue(Name.ToString() + TEXT(" GlassColor uses Shared.Panel"),
						Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("GlassColor")), ColorValue)
						&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, SharedPalette.Panel));

					float IsCheckboxValue = -1.0f;
					TestTrue(Name.ToString() + TEXT(" sets expected IsCheckbox flag"),
						Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("IsCheckbox")), IsCheckboxValue)
						&& FMath::IsNearlyEqual(IsCheckboxValue, bExpectCheckbox ? 1.0f : 0.0f, 0.01f));
				}
			}
			if (UImage* HoverPrompt = Cast<UImage>(Control->GetWidgetFromName(TEXT("HoverPromptImage"))))
			{
				TestTrue(Name.ToString() + TEXT(" HoverPromptImage starts hidden (opacity 0)"),
					FMath::IsNearlyZero(HoverPrompt->GetRenderOpacity(), 0.01f));
				if (UMaterialInstanceDynamic* HoverMid = HoverPrompt->GetDynamicMaterial())
				{
					FLinearColor ColorValue = FLinearColor::Transparent;
					float FlowSpeed = 0.0f;
					TestTrue(Name.ToString() + TEXT(" HoverPromptImage Team1Color uses Team 1 Orange Primary"),
						HoverMid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team1Color")), ColorValue)
						&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team1Primary));
					TestTrue(Name.ToString() + TEXT(" HoverPromptImage Team2Color uses Team 2 Cyan Primary"),
						HoverMid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team2Color")), ColorValue)
						&& ArenaFrontEndMenuTests::CheckColorClose(ColorValue, Team2Primary));
					TestTrue(Name.ToString() + TEXT(" HoverPromptImage FlowSpeed is active"),
						HoverMid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("FlowSpeed")), FlowSpeed)
						&& FlowSpeed > 0.1f);
				}
			}
			else
			{
				AddError(Name.ToString() + TEXT(" missing HoverPromptImage"));
			}
			TestNotNull(Name.ToString() + TEXT(" exposes IndicatorImage layer"), Control->GetWidgetFromName(TEXT("IndicatorImage")));
		}
	}

	if (UArenaMenuNavButton* RefreshBlade = Cast<UArenaMenuNavButton>(Browser->GetWidgetFromName(TEXT("RefreshListAction"))))
	{
		RefreshBlade->SetBusy(true, FText::FromString(TEXT("REFRESHING")));
		TestTrue(TEXT("RefreshListAction reports busy"), RefreshBlade->GetIsBusy());
		if (UWidget* Spinner = RefreshBlade->GetWidgetFromName(TEXT("BusySpinnerImage")))
		{
			TestNotEqual(TEXT("RefreshListAction shows BusySpinnerImage while busy"), Spinner->GetVisibility(), ESlateVisibility::Collapsed);
		}
		RefreshBlade->SetBusy(false, FText::GetEmpty());
		TestFalse(TEXT("RefreshListAction clears busy"), RefreshBlade->GetIsBusy());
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

	UCommonSession_SearchResult* Echo = AddRoom(TEXT("ECHO CHAMBER"), TEXT("TDM"), TEXT("/Game/Maps/Nexus"), 2, 72, true);
	UCommonSession_SearchResult* Prime = AddRoom(TEXT("VECTOR PRIME"), TEXT("TDM"), TEXT("/Game/Maps/The Grid"), 3, 18, true);
	UCommonSession_SearchResult* Night = AddRoom(TEXT("NIGHT SHIFT"), nullptr, TEXT("/Game/Maps/Lobby"), 1, 24, true);
	UCommonSession_SearchResult* Zero = AddRoom(TEXT("ZERO GRAVITY"), TEXT("FFA"), TEXT("Nexus"), 4, 32, true);
	UCommonSession_SearchResult* Full = AddRoom(TEXT("CIRCUIT BREAKERS"), TEXT("TDM"), TEXT("The Grid"), 0, 38, true);
	UCommonSession_SearchResult* Friends = AddRoom(TEXT("AFTERGLOW"), TEXT("Team Deathmatch"), TEXT("Helix"), 5, 42, false);
	UCommonSession_SearchResult* Boundary = AddRoom(TEXT("OVERDRIVE"), TEXT("FFA"), TEXT("Sector 07"), 3, 60, true);
	UCommonSession_SearchResult* Unknown = AddRoom(TEXT("FINAL LAP"), TEXT("TDM"), TEXT("Helix"), 4, 9999, false);
	Prime->Result.Session.OwningUserName = TEXT("Nova");
	Prime->Result.Session.SessionSettings.bAllowJoinInProgress = true;
	Full->Result.Session.OwningUserName = TEXT("Circuit Breakers");
	Full->Result.Session.SessionSettings.bIsDedicated = true;
	Full->Result.Session.SessionSettings.bIsLANMatch = true;
	Full->Result.Session.SessionSettings.bAllowInvites = true;
	if (UFunction* FilterSessionsFunc = Browser->FindFunction(TEXT("FilterSessions")))
	{
		Browser->ProcessEvent(FilterSessionsFunc, nullptr);
	}
	TestEqual(TEXT("All rooms"), List->GetNumItems(), 8);
	TestTrue(TEXT("Initial selection is the fastest room"), List->GetSelectedItem() == Prime);
	TestEqual(TEXT("The briefing identifies the host"), ReadText(TEXT("RoomHostName")), FString(TEXT("Nova")));
	TestEqual(TEXT("Online session network"), ReadText(TEXT("RoomNetwork")), FString(TEXT("ONLINE")));
	TestEqual(TEXT("Late joins allowed"), ReadText(TEXT("RoomLateJoin")), FString(TEXT("ALLOWED")));
	TestEqual(TEXT("Invites disabled"), ReadText(TEXT("RoomInvites")), FString(TEXT("DISABLED")));
	auto CheckRoomOverview = [&](const TCHAR* Title, const TCHAR* Map, const TCHAR* Mode, const TCHAR* Players, const TCHAR* Latency)
	{
		TestEqual(TEXT("Selected room name"), ReadText(TEXT("SelectedRoomText")), FString(Title));
		TestEqual(TEXT("Selected map"), ReadText(TEXT("BriefingMapName")), FString(Map));
		TestEqual(TEXT("Selected mode"), ReadText(TEXT("MapModeText")), FString(Mode));
		TestEqual(TEXT("Selected players and capacity"), ReadText(TEXT("BriefingPlayers")), FString(Players));
		TestEqual(TEXT("Selected latency"), ReadText(TEXT("BriefingLatency")), FString(Latency));
	};
	CheckRoomOverview(TEXT("VECTOR PRIME"), TEXT("The Grid"), TEXT("TDM"), TEXT("3 / 6"), TEXT("18 ms"));
	TestNull(TEXT("The artwork does not repeat latency"), Browser->GetWidgetFromName(TEXT("MapPingText")));
	TestNull(TEXT("The header does not repeat capacity"), Browser->GetWidgetFromName(TEXT("OpenSlotsText")));
	TestTrue(TEXT("Can join an open room"), Button(TEXT("JoinSelectedAction"))->IsInteractionEnabled());
	TestTrue(TEXT("An open room exposes the footer shortcut"), JoinShortcut->IsVisible());
	ArenaFrontEndMenuTests::CapturePreviewIfRendering(Browser, TEXT("browser-rooms.png"), 0.0f, true);

	// Capture hover marquee preview on a visible filter checkbox (using shared M_UI_BoundActionPrompt layer), then restore idle state.
	if (FApp::CanEverRender())
	{
		auto SetHoverPreview = [Browser](FName ControlName, float Value)
		{
			if (UUserWidget* Control = Cast<UUserWidget>(Browser->GetWidgetFromName(ControlName)))
			{
				if (UImage* HoverPrompt = Cast<UImage>(Control->GetWidgetFromName(TEXT("HoverPromptImage"))))
				{
					HoverPrompt->SetRenderOpacity(Value);
					if (UMaterialInstanceDynamic* HoverMid = HoverPrompt->GetDynamicMaterial())
					{
						HoverMid->SetScalarParameterValue(TEXT("TimeOffset"), 0.25f);
					}
				}
				if (UImage* Indicator = Cast<UImage>(Control->GetWidgetFromName(TEXT("IndicatorImage"))))
				{
					if (UMaterialInstanceDynamic* IndMid = Indicator->GetDynamicMaterial())
					{
						IndMid->SetScalarParameterValue(TEXT("IsHovered"), Value);
					}
				}
			}
		};
		SetHoverPreview(TEXT("PublicFilter"), 1.0f);
		ArenaFrontEndMenuTests::CapturePreviewIfRendering(Browser, TEXT("browser-hover.png"), 0.0f, true);
		SetHoverPreview(TEXT("PublicFilter"), 0.0f);
	}

	if (FApp::CanEverRender())
	{
		UUserWidget* Entry = List->GetEntryWidgetFromItem<UUserWidget>(Full);
		UCommonButtonBase* Row = Entry ? Cast<UCommonButtonBase>(Entry->GetWidgetFromName(TEXT("SessionButton"))) : nullptr;
		if (!TestNotNull(TEXT("Room row generated"), Row))
		{
			return false;
		}
		UUserWidget* SelectedEntry = List->GetEntryWidgetFromItem<UUserWidget>(Prime);
		UUserWidget* SelectedRow = SelectedEntry ? Cast<UUserWidget>(SelectedEntry->GetWidgetFromName(TEXT("SessionButton"))) : nullptr;
		if (TestNotNull(TEXT("Selected room row generated"), SelectedRow))
		{
			auto CheckField = [this, SelectedRow](FName Name, const TCHAR* Expected)
			{
				const UTextBlock* Field = Cast<UTextBlock>(SelectedRow->GetWidgetFromName(Name));
				if (TestNotNull(Name.ToString(), Field))
				{
					TestEqual(Name.ToString() + TEXT(" stays visible in the list"), Field->GetText().ToString(), FString(Expected));
				}
			};
			CheckField(TEXT("RoomNameText"), TEXT("VECTOR PRIME"));
			CheckField(TEXT("GameModeText"), TEXT("TDM"));
			CheckField(TEXT("MapNameText"), TEXT("The Grid"));
			CheckField(TEXT("PlayersText"), TEXT("3 / 6"));
			CheckField(TEXT("PingText"), TEXT("18 ms"));
		}

		Row->ProcessEvent(Row->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
		TestTrue(TEXT("Clicking a row selects its session"), List->GetSelectedItem() == Full);
	}
	else
	{
		List->SetSelectedItem(Full);
	}
	TestTrue(TEXT("Full room is inspectable"), List->GetSelectedItem() == Full);
	CheckRoomOverview(TEXT("CIRCUIT BREAKERS"), TEXT("The Grid"), TEXT("TDM"), TEXT("6 / 6"), TEXT("38 ms"));
	TestEqual(TEXT("Duplicate host name falls back to hosting type"), ReadText(TEXT("RoomHostName")), FString(TEXT("DEDICATED SERVER")));
	TestEqual(TEXT("Selection updates network"), ReadText(TEXT("RoomNetwork")), FString(TEXT("LAN")));
	TestEqual(TEXT("Selection updates late joins"), ReadText(TEXT("RoomLateJoin")), FString(TEXT("DISABLED")));
	TestEqual(TEXT("Selection updates invites"), ReadText(TEXT("RoomInvites")), FString(TEXT("ALLOWED")));
	TestFalse(TEXT("Full room cannot be joined"), Button(TEXT("JoinSelectedAction"))->IsInteractionEnabled());
	TestFalse(TEXT("A full room hides the footer shortcut"), JoinShortcut->IsVisible());
	Click(TEXT("HideFullFilter"));
	TestEqual(TEXT("Hide full"), List->GetNumItems(), 7);
	TestTrue(TEXT("Selection follows the filtered list"), List->GetSelectedItem() == Prime);
	Click(TEXT("PublicFilter"));
	TestEqual(TEXT("Friends only excluded"), List->GetNumItems(), 5);
	Click(TEXT("PingFilter"));
	TestEqual(TEXT("Strict latency cutoff"), List->GetNumItems(), 3);
	UTextBlock* TdmLabel = Cast<UTextBlock>(Button(TEXT("TdmTab"))->GetWidgetFromName(TEXT("ButtonTextBlock")));
	if (TestNotNull(TEXT("TDM tab exposes the shared label"), TdmLabel))
	{
		TestTrue(TEXT("Tab count follows filters"), TdmLabel->GetText().ToString().Contains(TEXT("(2)")));
	}
	TestTrue(TEXT("Filters reflect their selected state"), Button(TEXT("PingFilter"))->GetSelected());
	const TSharedRef<SEditableText> SlateSearch = StaticCastSharedRef<SEditableText>(Search->TakeWidget());
	SlateSearch->SetText(FText::FromString(TEXT(" tDm ")));
	TestTrue(TEXT("TDM includes legacy lobbies"), List->GetListItems() == TArray<UObject*>{Prime, Night});
	SlateSearch->SetText(FText::FromString(TEXT("  TEAM deathMATCH ")));
	TestTrue(TEXT("Full mode alias ignores case and whitespace"), List->GetListItems() == TArray<UObject*>{Prime, Night});
	SlateSearch->SetText(FText::FromString(TEXT("a")));
	TestTrue(TEXT("A matches Nova and FFA but not the legacy lobby"), List->GetListItems() == TArray<UObject*>{Prime, Zero});
	for (const TCHAR* Fragment : {TEXT("ea"), TEXT("team"), TEXT("match"), TEXT("td")})
	{
		SlateSearch->SetText(FText::FromString(Fragment));
		TestEqual(FString::Printf(TEXT("Mode fragment '%s' does not expand to TDM"), Fragment), List->GetNumItems(), 0);
	}
	SlateSearch->SetText(FText::FromString(TEXT("tOr pR")));
	TestTrue(TEXT("Partial room title ignores case"), List->GetListItems() == TArray<UObject*>{Prime});
	SlateSearch->SetText(FText::FromString(TEXT("  ffa ")));
	TestEqual(TEXT("Search mode"), List->GetNumItems(), 1);
	TestTrue(TEXT("Search selects the matching session"), List->GetSelectedItem() == Zero);
	CheckRoomOverview(TEXT("ZERO GRAVITY"), TEXT("Nexus"), TEXT("FFA"), TEXT("2 / 6"), TEXT("32 ms"));
	SlateSearch->SetText(FText::FromString(TEXT("host-night")));
	TestEqual(TEXT("Search host"), List->GetNumItems(), 1);
	SlateSearch->SetText(FText::FromString(TEXT("nexus")));
	TestEqual(TEXT("Search arena"), List->GetNumItems(), 1);
	SlateSearch->SetText(FText::FromString(TEXT("no-match")));
	TestEqual(TEXT("Empty results"), List->GetNumItems(), 0);
	TestFalse(TEXT("Empty results cannot join"), Button(TEXT("JoinSelectedAction"))->IsInteractionEnabled());
	TestTrue(TEXT("Empty selection clears the previous host"), ReadText(TEXT("RoomHostName")).IsEmpty());
	TestTrue(TEXT("Empty selection clears the previous network"), ReadText(TEXT("RoomNetwork")).IsEmpty());
	CheckRoomOverview(TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""));
	ArenaFrontEndMenuTests::CapturePreviewIfRendering(Browser, TEXT("browser-empty.png"), 0.0f, true);
	SlateSearch->SetText(FText::GetEmpty());
	TestEqual(TEXT("Clearing the query restores filtered rooms"), List->GetNumItems(), 3);
	CheckRoomOverview(TEXT("VECTOR PRIME"), TEXT("The Grid"), TEXT("TDM"), TEXT("3 / 6"), TEXT("18 ms"));

	// Exercise the real click bindings in both directions, including every combination of the three filters.
	UCommonSession_SearchResult* Unlisted = AddRoom(TEXT("UNLISTED"), TEXT("TDM"), TEXT("Helix"), 2, 59, true);
	Unlisted->Result.Session.SessionSettings.bShouldAdvertise = false;
	UCommonSession_SearchResult* NoPing = AddRoom(TEXT("NO PING"), TEXT("TDM"), TEXT("Nexus"), 2, -1, true);
	auto ToggleFilter = [&](FName Name, bool bChecked, const TArray<UObject*>& Expected)
	{
		Click(Name);
		const FString Step = Name.ToString() + (bChecked ? TEXT(" checked") : TEXT(" unchecked"));
		TestEqual(Step + TEXT(" visual selection"), Button(Name)->GetSelected(), bChecked);
		TestTrue(Step + TEXT(" returns the expected rooms in ping order"), List->GetListItems() == Expected);
		TestTrue(Step + TEXT(" keeps the selected room when still visible"), List->GetSelectedItem() == Prime);
	};

	ToggleFilter(TEXT("HideFullFilter"), false, {Prime, Night, Zero, Full});
	ToggleFilter(TEXT("PublicFilter"), false, {Prime, Night, Zero, Full, Friends, Unlisted});
	ToggleFilter(TEXT("HideFullFilter"), true, {Prime, Night, Zero, Friends, Unlisted});
	ToggleFilter(TEXT("PingFilter"), false, {Prime, Night, Zero, Friends, Unlisted, Boundary, Echo, Unknown, NoPing});
	ToggleFilter(TEXT("PublicFilter"), true, {Prime, Night, Zero, Boundary, Echo, NoPing});
	ToggleFilter(TEXT("HideFullFilter"), false, {Prime, Night, Zero, Full, Boundary, Echo, NoPing});
	const TArray<UObject*> AllRooms = {Prime, Night, Zero, Full, Friends, Unlisted, Boundary, Echo, Unknown, NoPing};
	ToggleFilter(TEXT("PublicFilter"), false, AllRooms);
	ToggleFilter(TEXT("PingFilter"), true, {Prime, Night, Zero, Full, Friends, Unlisted});
	ToggleFilter(TEXT("PingFilter"), false, AllRooms);
	SlateSearch->SetText(FText::FromString(TEXT("ea")));
	TestTrue(TEXT("EA matches BREAKERS but not the long TDM mode name"), List->GetListItems() == TArray<UObject*>{Full});
	SlateSearch->SetText(FText::FromString(TEXT("tdm")));
	TestTrue(TEXT("Both advertised mode names and legacy rooms match TDM"),
		List->GetListItems() == TArray<UObject*>{Prime, Night, Full, Friends, Unlisted, Echo, Unknown, NoPing});
	return !HasAnyErrors();
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSessionBrowserDebugCommandsTest, "Arena.UI.FrontEnd.SessionBrowserDebugCommands",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaSessionBrowserDebugCommandsTest::RunTest(const FString& Parameters)
{
	TestNotNull(TEXT("PIE mock console command is registered"),
		IConsoleManager::Get().FindConsoleObject(TEXT("Arena.UI.SessionBrowser.Mock")));

	ArenaFrontEndMenuTests::FMenuTestContext Context;
	if (!TestTrue(TEXT("Browser debug test context initialized"), Context.Initialize(true)))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	UClass* BrowserClass = LoadClass<UArenaActivatableWidget>(nullptr, TEXT("/Game/UI/Menu/Menu/W_SessionBrowserScreen.W_SessionBrowserScreen_C"));
	if (!TestNotNull(TEXT("W_SessionBrowserScreen class loaded"), BrowserClass))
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
	UArenaMenuNavButton* RefreshButton = Cast<UArenaMenuNavButton>(Browser->GetWidgetFromName(TEXT("RefreshListAction")));
	UCommonButtonBase* JoinButton = Cast<UCommonButtonBase>(Browser->GetWidgetFromName(TEXT("JoinSelectedAction")));
	UCommonButtonBase* QuickJoinButton = Cast<UCommonButtonBase>(Browser->GetWidgetFromName(TEXT("QuickJoinAction")));
	UCommonButtonBase* HostButton = Cast<UCommonButtonBase>(Browser->GetWidgetFromName(TEXT("HostRoomAction")));
	if (!TestNotNull(TEXT("ListView present"), List)
		|| !TestNotNull(TEXT("RefreshListAction present"), RefreshButton)
		|| !TestNotNull(TEXT("JoinSelectedAction present"), JoinButton)
		|| !TestNotNull(TEXT("QuickJoinAction present"), QuickJoinButton)
		|| !TestNotNull(TEXT("HostRoomAction present"), HostButton))
	{
		return false;
	}

	auto CheckRoomRow = [this, List](int32 Index, const TCHAR* ExpectedStatus, const TCHAR* ExpectedPing)
	{
		UUserWidget* Entry = List->GetEntryWidgetFromItem<UUserWidget>(List->GetItemAt(Index));
		UUserWidget* Row = Entry ? Cast<UUserWidget>(Entry->GetWidgetFromName(TEXT("SessionButton"))) : nullptr;
		if (!TestNotNull(FString::Printf(TEXT("Room row at index %d"), Index), Row))
		{
			return;
		}

		const UTextBlock* Status = Cast<UTextBlock>(Row->GetWidgetFromName(TEXT("StatusBadgeText")));
		const UTextBlock* Ping = Cast<UTextBlock>(Row->GetWidgetFromName(TEXT("PingText")));
		if (TestNotNull(TEXT("Room availability"), Status) && TestNotNull(TEXT("Room latency"), Ping))
		{
			TestEqual(TEXT("Availability stays independent of latency"), Status->GetText().ToString(), FString(ExpectedStatus));
			TestEqual(TEXT("Row latency uses session metadata"), Ping->GetText().ToString(), FString(ExpectedPing));
		}
	};

	TestTrue(TEXT("mixed preset succeeds"), FArenaSessionBrowserDebugCommands::ApplyPreset(Browser, TEXT("mixed")));
	TestEqual(TEXT("mixed preset populates 12 diverse rooms"), List->GetNumItems(), 12);
	TestTrue(TEXT("mixed preset selects a joinable room"), JoinButton->IsInteractionEnabled());
	TestFalse(TEXT("mixed preset clears refresh busy state"), RefreshButton->GetIsBusy());
	if (FApp::CanEverRender())
	{
		ArenaFrontEndMenuTests::CapturePreviewIfRendering(Browser, TEXT("browser-mixed.png"), 0.0f, true);
		CheckRoomRow(0, TEXT("OPEN"), TEXT("18 ms"));
		CheckRoomRow(3, TEXT("LAST SLOT"), TEXT("34 ms"));
		CheckRoomRow(4, TEXT("FULL"), TEXT("38 ms"));
		CheckRoomRow(6, TEXT("FRIENDS ONLY"), TEXT("44 ms"));
	}

	TestTrue(TEXT("full preset succeeds"), FArenaSessionBrowserDebugCommands::ApplyPreset(Browser, TEXT("full")));
	TestEqual(TEXT("full preset populates 4 full rooms"), List->GetNumItems(), 4);
	TestFalse(TEXT("full preset disables JoinSelectedAction"), JoinButton->IsInteractionEnabled());
	if (FApp::CanEverRender())
	{
		ArenaFrontEndMenuTests::CapturePreviewIfRendering(Browser, TEXT("browser-full.png"), 0.0f, true);
		CheckRoomRow(3, TEXT("FULL"), TEXT("152 ms"));
	}

	TestTrue(TEXT("latency preset succeeds"), FArenaSessionBrowserDebugCommands::ApplyPreset(Browser, TEXT("latency")));
	TestEqual(TEXT("latency preset populates 8 rooms"), List->GetNumItems(), 8);
	TestTrue(TEXT("latency preset enables JoinSelectedAction"), JoinButton->IsInteractionEnabled());
	if (FApp::CanEverRender())
	{
		ArenaFrontEndMenuTests::CapturePreviewIfRendering(Browser, TEXT("browser-latency.png"), 0.0f, true);
		CheckRoomRow(5, TEXT("OPEN"), TEXT("135 ms"));
		CheckRoomRow(6, TEXT("LAST SLOT"), TEXT("240 ms"));
		CheckRoomRow(7, TEXT("OPEN"), TEXT("—"));
	}

	TestTrue(TEXT("scroll preset succeeds"), FArenaSessionBrowserDebugCommands::ApplyPreset(Browser, TEXT("scroll"), 30));
	TestEqual(TEXT("scroll preset populates requested count"), List->GetNumItems(), 30);

	TestTrue(TEXT("searching preset succeeds"), FArenaSessionBrowserDebugCommands::ApplyPreset(Browser, TEXT("searching")));
	TestEqual(TEXT("searching preset clears room rows"), List->GetNumItems(), 0);
	TestTrue(TEXT("searching preset marks RefreshListAction busy"), RefreshButton->GetIsBusy());
	TestFalse(TEXT("searching preset disables QuickJoinAction"), QuickJoinButton->GetIsEnabled());
	TestFalse(TEXT("searching preset disables HostRoomAction"), HostButton->GetIsEnabled());

	TestTrue(TEXT("empty preset succeeds after searching"), FArenaSessionBrowserDebugCommands::ApplyPreset(Browser, TEXT("empty")));
	TestEqual(TEXT("empty preset leaves 0 rooms"), List->GetNumItems(), 0);
	TestFalse(TEXT("empty preset unlocks RefreshListAction busy state"), RefreshButton->GetIsBusy());
	TestTrue(TEXT("empty preset re-enables QuickJoinAction"), QuickJoinButton->GetIsEnabled());
	TestTrue(TEXT("empty preset re-enables HostRoomAction"), HostButton->GetIsEnabled());
	TestFalse(TEXT("empty preset keeps JoinSelectedAction disabled"), JoinButton->IsInteractionEnabled());

	TestFalse(TEXT("unknown preset returns false"), FArenaSessionBrowserDebugCommands::ApplyPreset(Browser, TEXT("does-not-exist")));

	return !HasAnyErrors();
}
#endif

#endif
