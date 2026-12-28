// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/WidgetAnimation.h"
#include "AssetCompilingManager.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "CommonActionWidget.h"
#include "CommonButtonBase.h"
#include "CommonRotator.h"
#include "CommonSessionSubsystem.h"
#include "CommonUserSubsystem.h"
#include "Components/BackgroundBlur.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/DynamicEntryBox.h"
#include "Components/EditableText.h"
#include "Components/ListView.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/RetainerBox.h"
#include "Components/ScrollBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "TextureResource.h"
#include "Input/CommonBoundActionButton.h"
#include "Input/Events.h"
#include "Input/HittestGrid.h"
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
#include "Rendering/DrawElements.h"
#include "RenderingThread.h"
#include "ShaderCompiler.h"
#include "Slate/WidgetRenderer.h"
#include "Types/PaintArgs.h"
#include "UI/ArenaConfirmationScreen.h"
#include "UI/ArenaCreditsWidget.h"
#include "UI/ArenaMainMenuWidget.h"
#include "UI/ArenaMenuNavButton.h"
#include "UI/ArenaSessionBrowserDebugCommands.h"
#include "UI/ArenaStartupWidget.h"
#include "UI/ArenaTabButtonBase.h"
#include "UI/ArenaUIColorLibrary.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/SVirtualWindow.h"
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

	void SavePreviewPng(const FString& FileName, UTextureRenderTarget2D* Target, const TArray<FColor>& Pixels)
	{
		// Save only encoded bytes. ExportRenderTarget2DAsPNG also serializes unused capacity in UE 5.9.
		TArray64<uint8> PngBytes;
		FImageUtils::PNGCompressImageArray(Target->SizeX, Target->SizeY, Pixels, PngBytes);
		const FString OutPath = FPaths::ProjectSavedDir() / TEXT("FrontEndPreview") / FileName;
		IFileManager::Get().MakeDirectory(*FPaths::GetPath(OutPath), true);
		FFileHelper::SaveArrayToFile(PngBytes, *OutPath);
	}

	void SavePreviewPng(const FString& FileName, UTextureRenderTarget2D* Target)
	{
		FTextureRenderTargetResource* Resource = Target->GameThread_GetRenderTargetResource();
		TArray<FColor> Pixels;
		if (Resource && Resource->ReadPixels(Pixels))
		{
			SavePreviewPng(FileName, Target, Pixels);
		}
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
		SavePreviewPng(FileName, RenderTarget);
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
	ArenaFrontEndMenuTests::CapturePreviewIfRendering(StartupWidget, TEXT("startup-waiting.png"), 0.0f, true);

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
		TestNotNull(TEXT("Brand title retains PROJECT"), BrandTitle->GetWidgetFromName(TEXT("HeroEyebrow")));
		TestNotNull(TEXT("Brand title retains MAYHEM"), BrandTitle->GetWidgetFromName(TEXT("HeroTitle")));
		TestNull(TEXT("Brand title has no loading mark"), BrandTitle->GetWidgetFromName(TEXT("SlashesImage")));
		TestNull(TEXT("Brand title reserves no icon space"), BrandTitle->GetWidgetFromName(TEXT("SlashesSizeBox")));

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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaCreditsPlaybackTest, "Arena.UI.FrontEnd.Credits.Playback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaCreditsPlaybackTest::RunTest(const FString& Parameters)
{
	FArenaCreditsPlayback Playback;
	Playback.Start(2.0f);
	TestFalse(TEXT("Initial hold"), Playback.Advance(1.0f, 100.0f, 50.0f, 3.0f));
	TestEqual(TEXT("Hold keeps the top"), Playback.Position, 0.0f);
	Playback.bPaused = true;
	TestFalse(TEXT("Pause freezes initial hold"), Playback.Advance(20.0f, 100.0f, 50.0f, 3.0f));
	Playback.bPaused = false;
	Playback.Advance(1.5f, 100.0f, 50.0f, 3.0f);
	TestEqual(TEXT("Unused time advances at configured speed"), Playback.Position, 25.0f);
	TestFalse(TEXT("Last line held"), Playback.Advance(4.0f, 100.0f, 50.0f, 3.0f));
	TestEqual(TEXT("Last line fully reached"), Playback.Position, 100.0f);
	Playback.Browse(72.0f, 100.0f);
	TestFalse(TEXT("Pause at end blocks return"), Playback.Advance(20.0f, 100.0f, 50.0f, 3.0f));
	Playback.Browse(-50.0f, 100.0f);
	TestEqual(TEXT("Reverse from end"), Playback.Position, 50.0f);
	Playback.bPaused = false;
	TestFalse(TEXT("Reaching the end again restarts hold"), Playback.Advance(3.5f, 100.0f, 50.0f, 3.0f));
	TestTrue(TEXT("Hold expires once resumed"), Playback.Advance(0.5f, 100.0f, 50.0f, 3.0f));
	Playback.Start(0.0f);
	Playback.Browse(1000.0f, 1000.0f);
	Playback.Browse(-72.0f, 800.0f);
	TestEqual(TEXT("First reverse step uses the new end after a paused resize"), Playback.Position, 728.0f);
	TestTrue(TEXT("Browsing the resized list stays paused"), Playback.bPaused);

	Playback.Start(0.0f);
	TestFalse(TEXT("Old end has half a second left"), Playback.Advance(4.5f, 100.0f, 50.0f, 3.0f));
	Playback.bPaused = true;
	Playback.Browse(72.0f, 150.0f);
	TestEqual(TEXT("One step reaches the expanded end"), Playback.Position, 150.0f);
	TestTrue(TEXT("Reaching the expanded end stays paused"), Playback.bPaused);
	Playback.bPaused = false;
	TestFalse(TEXT("The expanded end restarts the hold"), Playback.Advance(2.5f, 150.0f, 50.0f, 3.0f));
	Playback.Browse(72.0f, 150.0f);
	Playback.bPaused = false;
	TestTrue(TEXT("Browsing at the unchanged end preserves the remaining hold"), Playback.Advance(0.5f, 150.0f, 50.0f, 3.0f));

	Playback.Start(1.0f);
	TestFalse(TEXT("A short list observes both holds"), Playback.Advance(2.0f, 0.0f, 50.0f, 2.0f));
	TestTrue(TEXT("A short list returns"), Playback.Advance(1.0f, 0.0f, 50.0f, 2.0f));

	for (const int32 Rate : {30, 60})
	{
		Playback.Start(1.3f);
		int32 Frames = 1;
		while (!Playback.Advance(1.0f / Rate, 423.0f, 40.0f, 2.2f) && Frames < 20 * Rate)
		{
			++Frames;
		}
		TestTrue(TEXT("Duration differs by at most one frame"), FMath::Abs(float(Frames) / Rate - 14.075f) <= 1.0f / Rate);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaCreditsScreenTest, "Arena.UI.FrontEnd.Credits.Screen",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaCreditsScreenTest::RunTest(const FString& Parameters)
{
	ArenaFrontEndMenuTests::FMenuTestContext Context;
	if (!TestTrue(TEXT("Credits context initialized"), Context.Initialize(true)))
	{
		return false;
	}
	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	UClass* MenuClass = LoadClass<UArenaMainMenuWidget>(nullptr, TEXT("/Game/UI/Menu/W_MainMenu.W_MainMenu_C"));
	const FSoftClassProperty* ScreenProperty = FindFProperty<FSoftClassProperty>(UArenaMainMenuWidget::StaticClass(), TEXT("CreditsScreenClass"));
	if (!MenuClass || !ScreenProperty)
	{
		AddError(TEXT("Missing main menu or Credits class reference"));
		return false;
	}
	UClass* PageClass = ScreenProperty->ContainerPtrToValuePtr<TSoftClassPtr<UCommonActivatableWidget>>(MenuClass->GetDefaultObject())->LoadSynchronous();
	if (!TestTrue(TEXT("Menu links to Credits"), PageClass && PageClass->IsChildOf(UArenaCreditsWidget::StaticClass())))
	{
		return false;
	}

	UArenaCreditsWidget* Page = CreateWidget<UArenaCreditsWidget>(Context.PlayerController, PageClass);
	if (!TestNotNull(TEXT("Page created"), Page))
	{
		return false;
	}
	TSharedRef<SWidget> Slate = Page->TakeWidget();
	Page->ActivateWidget();
	ON_SCOPE_EXIT
	{
		Page->DeactivateWidget();
	};
	TestTrue(TEXT("Page accepts focus"), Page->IsFocusable() && Page->GetDesiredFocusTarget() == Page);
	TestNotNull(TEXT("Fixed action bar"), Page->GetWidgetFromName(TEXT("BottomActionBar")));
	UDynamicEntryBox* Entries = Cast<UDynamicEntryBox>(Page->GetWidgetFromName(TEXT("Entries")));
	UScrollBox* Scroll = Cast<UScrollBox>(Page->GetWidgetFromName(TEXT("CreditsScroll")));
	if (!TestNotNull(TEXT("Entries"), Entries) || !TestNotNull(TEXT("Viewport"), Scroll))
	{
		return false;
	}
	const UTextBlock* Title = Cast<UTextBlock>(Page->GetWidgetFromName(TEXT("PageTitle")));
	TestTrue(TEXT("Title uses shared text color"), Title && ArenaFrontEndMenuTests::CheckColorClose(
		Title->GetColorAndOpacity().GetSpecifiedColor(), UArenaUIColorLibrary::GetSharedPalette().Text));
	const UImage* Gate = Cast<UImage>(Page->GetWidgetFromName(TEXT("ArenaBackdrop")));
	const UBackgroundBlur* Blur = Cast<UBackgroundBlur>(Page->GetWidgetFromName(TEXT("BackdropBlur")));
	const UWidget* Scrim = Page->GetWidgetFromName(TEXT("Backdrop"));
	TestTrue(TEXT("Blurred gate remains visible behind a translucent scrim"),
		Gate && Gate->IsVisible() && Blur && Blur->IsVisible() && Blur->GetBlurStrength() > 0.0f
		&& Scrim && Scrim->GetRenderOpacity() < 1.0f);
	const UMaterialInstanceDynamic* GateMaterial = Gate ? Cast<UMaterialInstanceDynamic>(Gate->GetBrush().GetResourceObject()) : nullptr;
	if (TestNotNull(TEXT("Loading gate uses a dynamic material"), GateMaterial))
	{
		auto CheckGateColor = [this, GateMaterial](FName Name, const FLinearColor& Expected)
		{
			FLinearColor Actual;
			TestTrue(FString::Printf(TEXT("Gate palette %s"), *Name.ToString()),
				GateMaterial->GetVectorParameterValue(FMaterialParameterInfo(Name), Actual) && Actual.Equals(Expected));
		};
		const FArenaSharedPalette Shared = UArenaUIColorLibrary::GetSharedPalette();
		CheckGateColor(TEXT("BackgroundColor"), Shared.Background);
		CheckGateColor(TEXT("PanelColor"), Shared.Panel);
		for (int32 TeamId : {1, 2})
		{
			const FArenaFactionPalette Team = UArenaUIColorLibrary::GetTeamPalette(TeamId);
			CheckGateColor(FName(*FString::Printf(TEXT("Team%dPrimary"), TeamId)), Team.Primary);
			CheckGateColor(FName(*FString::Printf(TEXT("Team%dHighlight"), TeamId)), Team.Highlight);
		}
	}
	const UImage* Rail = Cast<UImage>(Page->GetWidgetFromName(TEXT("ClashBarImage")));
	const UMaterialInstanceDynamic* Material = Rail ? Cast<UMaterialInstanceDynamic>(Rail->GetBrush().GetResourceObject()) : nullptr;
	if (TestNotNull(TEXT("Title rail has its own material"), Material))
	{
		for (int32 TeamId : {1, 2})
		{
			FLinearColor Color;
			const FName Parameter(*FString::Printf(TEXT("Team%dColor"), TeamId));
			TestTrue(TEXT("Title rail uses both team colors"), Material->GetVectorParameterValue(FMaterialParameterInfo(Parameter), Color)
				&& ArenaFrontEndMenuTests::CheckColorClose(Color, UArenaUIColorLibrary::GetTeamColor(TeamId, EArenaFactionColorRole::Primary)));
		}
	}
	TestEqual(TEXT("Vertical list"), Entries->GetBoxType(), EDynamicBoxType::Vertical);
	TestEqual(TEXT("Starts at the top"), Scroll->GetScrollOffset(), 0.0f);
	int32 Displayed = 0;
	for (const FUIActionBindingHandle& Handle : Page->GetActionBindings())
	{
		if (Handle.GetDisplayInActionBar())
		{
			++Displayed;
			TestFalse(TEXT("Each prompt has a label"), Handle.GetDisplayName().IsEmpty());
		}
	}
	TestEqual(TEXT("Two directions, playback and back"), Displayed, 4);

	const FObjectProperty* TableProperty = FindFProperty<FObjectProperty>(PageClass, TEXT("CreditsTable"));
	if (!TestNotNull(TEXT("Roster property"), TableProperty))
	{
		return false;
	}
	const UDataTable* Roster = Cast<UDataTable>(TableProperty->GetObjectPropertyValue_InContainer(Page));
	if (!TestNotNull(TEXT("Shipped roster is bound"), Roster)
		|| !TestEqual(TEXT("Shipped roster asset"), Roster->GetPathName(), FString(TEXT("/Game/UI/Menu/Credits/DT_Credits.DT_Credits")))
		|| !TestTrue(TEXT("Roster uses credit rows"), Roster->GetRowStruct() == FArenaCreditRow::StaticStruct()))
	{
		return false;
	}

	TArray<FArenaCreditRow*> Rows;
	Roster->GetAllRows(TEXT("Credits.Screen"), Rows);
	Rows.RemoveAll([](const FArenaCreditRow* Row)
	{
		return Row->Section.IsEmptyOrWhitespace() && Row->Role.IsEmptyOrWhitespace()
			&& Row->Attribution.IsEmptyOrWhitespace() && Row->Details.IsEmptyOrWhitespace();
	});
	Rows.StableSort([](const FArenaCreditRow& Left, const FArenaCreditRow& Right)
	{
		return Left.SortOrder < Right.SortOrder;
	});
	if (!TestFalse(TEXT("Shipped roster has nonblank rows"), Rows.IsEmpty())
		|| !TestEqual(TEXT("One entry per nonblank roster row"), Entries->GetAllEntries().Num(), Rows.Num()))
	{
		return false;
	}
	for (int32 Index = 0; Index < Rows.Num(); ++Index)
	{
		const UUserWidget* Entry = Entries->GetAllEntries()[Index];
		auto CheckField = [this, Entry, Index](const TCHAR* Field, const FText& Expected)
		{
			const UTextBlock* Text = Cast<UTextBlock>(Entry->GetWidgetFromName(Field));
			TestTrue(FString::Printf(TEXT("Roster entry %d matches %s"), Index, Field), Text
				&& (Expected.IsEmptyOrWhitespace() ? Text->GetVisibility() == ESlateVisibility::Collapsed
					: Text->IsVisible() && Text->GetText().EqualTo(Expected)));
		};
		CheckField(TEXT("SectionText"), Rows[Index]->Section);
		CheckField(TEXT("RoleText"), Rows[Index]->Role);
		CheckField(TEXT("AttributionText"), Rows[Index]->Attribution);
		CheckField(TEXT("DetailsText"), Rows[Index]->Details);
	}

	UDataTable* Table = NewObject<UDataTable>(Page);
	Table->RowStruct = FArenaCreditRow::StaticStruct();
	Page->DeactivateWidget();
	TableProperty->SetObjectPropertyValue_InContainer(Page, Table);
	Page->ActivateWidget();
	TestEqual(TEXT("Empty table shows a single message"), Entries->GetAllEntries().Num(), 1);
	Page->DeactivateWidget();
	FArenaCreditRow Row;
	Row.SortOrder = 20;
	Row.Attribution = FText::FromString(TEXT("Ludens Studio"));
	const FText Multiline = FText::FromString(TEXT("Credits\n制作名单"));
	Row.Details = Multiline;
	Table->AddRow(TEXT("Studio"), Row);
	Row.SortOrder = 10;
	Row.Attribution = FText::FromString(TEXT("Project Mayhem"));
	Row.Details = FText::FromString(FString::ChrN(180, TEXT('A')));
	Table->AddRow(TEXT("Project"), Row);
	Table->AddRow(TEXT("Blank"), FArenaCreditRow());
	Page->ActivateWidget();
	if (TestEqual(TEXT("Blank rows skipped, old entries removed"), Entries->GetAllEntries().Num(), 2))
	{
		UUserWidget* First = Entries->GetAllEntries()[0];
		UTextBlock* Name = Cast<UTextBlock>(First->GetWidgetFromName(TEXT("AttributionText")));
		UTextBlock* Role = Cast<UTextBlock>(First->GetWidgetFromName(TEXT("RoleText")));
		UTextBlock* Details = Cast<UTextBlock>(First->GetWidgetFromName(TEXT("DetailsText")));
		const UTextBlock* SecondDetails = Cast<UTextBlock>(Entries->GetAllEntries()[1]->GetWidgetFromName(TEXT("DetailsText")));
		TestTrue(TEXT("Explicit line break preserved"), SecondDetails && SecondDetails->GetText().EqualTo(Multiline));

		// Slate uses the allotted width from paint to resolve auto-wrapping on the next prepass.
		const FVector2D Size(1280.0, 720.0);
		const FGeometry Geometry = FGeometry::MakeRoot(Size, FSlateLayoutTransform());
		TSharedRef<SVirtualWindow> Window = SNew(SVirtualWindow).Size(Size);
		FHittestGrid Grid;
		Grid.SetHittestArea(FVector2D::ZeroVector, Size);
		for (int32 Pass = 0; Pass < 3; ++Pass)
		{
			Slate->SlatePrepass(1.0f);
			FPaintArgs Args(&Window.Get(), Grid, FVector2D::ZeroVector, FApp::GetCurrentTime(), 0.0f);
			FSlateWindowElementList Elements(Window);
			Slate->Paint(Args, Geometry, Geometry.GetLayoutBoundingRect(), Elements, 0, FWidgetStyle(), true);
		}
		if (TestNotNull(TEXT("Long details"), Details))
		{
			const FSlateRect Bounds = Details->GetCachedGeometry().GetLayoutBoundingRect();
			const FSlateRect Viewport = Scroll->GetCachedGeometry().GetLayoutBoundingRect();
			TestTrue(TEXT("Unbroken details text preserved"), Details->GetText().EqualTo(Row.Details));
			TestTrue(TEXT("Unbroken details wrap to multiple lines"), SecondDetails
				&& SecondDetails->GetDesiredSize().Y > 0.0f && Details->GetDesiredSize().Y >= SecondDetails->GetDesiredSize().Y
				&& Details->GetCachedGeometry().GetLocalSize().Y + 1.0f >= Details->GetDesiredSize().Y);
			TestTrue(TEXT("Wrapped text fits its allotted width and scroll viewport"), Bounds.GetSize().X > 0.0f
				&& Details->GetDesiredSize().X <= Details->GetCachedGeometry().GetLocalSize().X + 1.0f
				&& Bounds.Left >= Viewport.Left - 1.0f && Bounds.Right <= Viewport.Right + 1.0f);
		}
		TestTrue(TEXT("Sort order feeds row text"), Name && Name->GetText().EqualTo(Row.Attribution));
		TestTrue(TEXT("Missing role collapses"), Role && Role->GetVisibility() == ESlateVisibility::Collapsed);
	}
	return true;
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

	// Verify all nav blades exist and carry expected semantic metadata.
	const TCHAR* NonDestructiveNames[] = {
		TEXT("QuickplayButton"),
		TEXT("HostGameButton"),
		TEXT("BrowseServersButton"),
		TEXT("SettingsButton"),
		TEXT("CreditsButton")
	};
	for (const TCHAR* Name : NonDestructiveNames)
	{
		UArenaMenuNavButton* Blade = Cast<UArenaMenuNavButton>(MainMenu->GetWidgetFromName(Name));
		if (TestNotNull(Name, Blade))
		{
			TestFalse(FString::Printf(TEXT("%s is non-destructive"), Name), Blade->GetIsDestructive());
		}
	}

	if (UArenaMenuNavButton* Credits = Cast<UArenaMenuNavButton>(MainMenu->GetWidgetFromName(TEXT("CreditsButton"))))
	{
		TestTrue(TEXT("Credits participates in menu navigation"), Credits->IsFocusable() && Credits->GetVisibility() == ESlateVisibility::Visible);
		TestFalse(TEXT("InitNavButtons supplies Credits metadata"), Credits->GetSubtitleText().IsEmpty());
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
		ArenaFrontEndMenuTests::CapturePreviewIfRendering(MainMenu, TEXT("mainmenu-busy.png"), 0.0f, true);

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

	// The same pooled dialog must accept an arbitrary number of options and then return to a normal message.
	UWidgetSwitcher* Body = Cast<UWidgetSwitcher>(Dialog->GetWidgetFromName(TEXT("DialogContent")));
	UCommonRotator* Choice = Cast<UCommonRotator>(Dialog->GetWidgetFromName(TEXT("ChoiceRotator")));
	if (!TestTrue(TEXT("Shared dialog has an option selector"), Body && Choice))
	{
		return false;
	}

	UWidget* Message = Body->GetActiveWidget();
	UArenaChoiceDialogDescriptor* ChoiceDialog = NewObject<UArenaChoiceDialogDescriptor>();
	ChoiceDialog->Options = { INVTEXT("A"), INVTEXT("B"), INVTEXT("C") };
	ChoiceDialog->SelectedIndex = 2;
	Dialog->SetupDialog(ChoiceDialog, FCommonMessagingResultDelegate());
	TestTrue(TEXT("The selected value replaces the message"), Body->GetActiveWidget() == Dialog->GetWidgetFromName(TEXT("ChoiceRow")));
	TestEqual(TEXT("A third option can be preselected"), Choice->GetSelectedText().ToString(), FString(TEXT("C")));
	Choice->ShiftTextRight();
	TestEqual(TEXT("Selection wraps to the first option"), Choice->GetSelectedText().ToString(), FString(TEXT("A")));
	TestEqual(TEXT("A draft does not mutate the confirmed index"), ChoiceDialog->SelectedIndex, 2);

	UCommonGameDialogDescriptor* Descriptor = UCommonGameDialogDescriptor::CreateConfirmationYesNo(
		FText::FromString(TEXT("QUIT GAME")),
		FText::FromString(TEXT("Disconnect from the terminal and exit to desktop?")));
	Dialog->SetupDialog(Descriptor, FCommonMessagingResultDelegate());
	TestTrue(TEXT("A normal confirmation restores the original message"), Message && Body->GetActiveWidget() == Message);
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
	UImage* Frame = Cast<UImage>(First->GetWidgetFromName(TEXT("FrameImage")));
	UMaterialInstanceDynamic* Surface = Frame ? Frame->GetDynamicMaterial() : nullptr;
	float GlassValue = 0.0f;
	TestTrue(TEXT("The shared blade keeps its original surface by default"),
		Surface && Surface->GetScalarParameterValue(FMaterialParameterInfo(TEXT("SmokedGlass")), GlassValue)
		&& FMath::IsNearlyZero(GlassValue));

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
							ArenaFrontEndMenuTests::SavePreviewPng(FileName, RT);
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
	UButton* ClearSearch = Cast<UButton>(Browser->GetWidgetFromName(TEXT("ClearSearch")));
	UWidget* FullNotice = Browser->GetWidgetFromName(TEXT("RoomFullNotice"));
	FObjectProperty* SearchProperty = FindFProperty<FObjectProperty>(BrowserClass, TEXT("SearchRequest"));
	if (!TestNotNull(TEXT("List available"), List) || !TestNotNull(TEXT("Search available"), Search)
		|| !TestNotNull(TEXT("Clear search button available"), ClearSearch)
		|| !TestNotNull(TEXT("Full room notice available"), FullNotice)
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
					float GlassValue = 0.0f;
					TestTrue(Name.ToString() + TEXT(" uses the translucent browser surface"),
						Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("SmokedGlass")), GlassValue) && GlassValue > 0.0f);
					TestTrue(Name.ToString() + TEXT(" reserves idle reflections for the primary action"),
						Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("TipRefraction")), GlassValue)
						&& (GlassValue > 0.0f) == (Name == TEXT("JoinSelectedAction")));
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
	TestEqual(TEXT("Initial room count"), ReadText(TEXT("RoomCountText")), FString(TEXT("8 ROOMS")));
	TestFalse(TEXT("An empty query hides the clear button"), ClearSearch->IsVisible());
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
	TestTrue(TEXT("A full room explains why joining is disabled"), FullNotice->IsVisible());
	Click(TEXT("HideFullFilter"));
	TestEqual(TEXT("Hide full"), List->GetNumItems(), 7);
	TestFalse(TEXT("Returning to an open room clears the full notice"), FullNotice->IsVisible());
	TestTrue(TEXT("Selection follows the filtered list"), List->GetSelectedItem() == Prime);
	Click(TEXT("PublicFilter"));
	TestEqual(TEXT("Friends only excluded"), List->GetNumItems(), 5);
	Click(TEXT("PingFilter"));
	TestEqual(TEXT("Strict latency cutoff"), List->GetNumItems(), 3);
	TestEqual(TEXT("Filtered count preserves the original total"), ReadText(TEXT("RoomCountText")), FString(TEXT("3 OF 8")));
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
	TestTrue(TEXT("A query with no matches can be cleared"), ClearSearch->IsVisible());
	TestTrue(TEXT("No results clear the previous count"), ReadText(TEXT("RoomCountText")).IsEmpty());
	TestTrue(TEXT("No matches point to the active filters"), ReadText(TEXT("NoGamesMessage")).Contains(TEXT("filters")));
	TestFalse(TEXT("Empty results cannot join"), Button(TEXT("JoinSelectedAction"))->IsInteractionEnabled());
	TestTrue(TEXT("Empty selection clears the previous host"), ReadText(TEXT("RoomHostName")).IsEmpty());
	TestTrue(TEXT("Empty selection clears the previous network"), ReadText(TEXT("RoomNetwork")).IsEmpty());
	CheckRoomOverview(TEXT(""), TEXT(""), TEXT(""), TEXT(""), TEXT(""));
	ArenaFrontEndMenuTests::CapturePreviewIfRendering(Browser, TEXT("browser-empty.png"), 0.0f, true);
	SlateSearch->SetText(FText::GetEmpty());
	TestEqual(TEXT("Clearing the query restores filtered rooms"), List->GetNumItems(), 3);
	SlateSearch->SetText(FText::FromString(TEXT("Nova")));
	TestEqual(TEXT("Search updates the filtered count"), ReadText(TEXT("RoomCountText")), FString(TEXT("1 OF 8")));
	ClearSearch->OnClicked.Broadcast();
	TestTrue(TEXT("Clear button empties the search field"), Search->GetText().IsEmpty());
	TestFalse(TEXT("Clear button hides itself"), ClearSearch->IsVisible());
	TestEqual(TEXT("Clear button preserves the other filters"), List->GetNumItems(), 3);
	TestEqual(TEXT("Clear button restores the filtered count"), ReadText(TEXT("RoomCountText")), FString(TEXT("3 OF 8")));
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

	UWidget* Preview = Browser->GetWidgetFromName(TEXT("ArenaPreview"));
	UWidget* Diagram = Browser->GetWidgetFromName(TEXT("ArenaDiagram"));
	if (TestNotNull(TEXT("Room map preview present"), Preview) && TestNotNull(TEXT("Fallback diagram present"), Diagram))
	{
		List->SetSelectedIndex(7);
		TestTrue(TEXT("A room without map data hides the previous map"),
			FMath::IsNearlyZero(Preview->GetRenderOpacity()) && Diagram->GetRenderOpacity() > 0.0f);
		List->SetSelectedIndex(0);
		TestTrue(TEXT("A known map replaces the diagram"),
			Preview->GetRenderOpacity() > 0.0f && FMath::IsNearlyZero(Diagram->GetRenderOpacity()));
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
	UWidget* LatencyWarning = Browser->GetWidgetFromName(TEXT("LatencyWarning"));
	if (TestNotNull(TEXT("Latency warning present in the details"), LatencyWarning))
	{
		List->SetSelectedIndex(6);
		TestTrue(TEXT("High latency displays a warning in addition to the number"), LatencyWarning->IsVisible());
		List->SetSelectedIndex(7);
		TestFalse(TEXT("Unknown latency clears the preceding warning"), LatencyWarning->IsVisible());
	}

	TestTrue(TEXT("scroll preset succeeds"), FArenaSessionBrowserDebugCommands::ApplyPreset(Browser, TEXT("scroll"), 30));
	TestEqual(TEXT("scroll preset populates requested count"), List->GetNumItems(), 30);

	TestTrue(TEXT("searching preset succeeds"), FArenaSessionBrowserDebugCommands::ApplyPreset(Browser, TEXT("searching")));
	TestEqual(TEXT("searching preset clears room rows"), List->GetNumItems(), 0);
	TestTrue(TEXT("searching preset marks RefreshListAction busy"), RefreshButton->GetIsBusy());
	TestFalse(TEXT("searching preset disables QuickJoinAction"), QuickJoinButton->GetIsEnabled());
	TestFalse(TEXT("searching preset disables HostRoomAction"), HostButton->GetIsEnabled());
	UWidget* ListRefreshStateBox = Browser->GetWidgetFromName(TEXT("ListRefreshStateBox"));
	UWidget* ListRefreshLoader = Browser->GetWidgetFromName(TEXT("ListRefreshLoader"));
	UClass* SlashLoaderClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/UI/Foundation/Widgets/W_ArenaSlashLoader.W_ArenaSlashLoader_C"));
	if (TestNotNull(TEXT("searching preset exposes ListRefreshStateBox"), ListRefreshStateBox)
		&& TestNotNull(TEXT("searching preset exposes ListRefreshLoader"), ListRefreshLoader)
		&& TestNotNull(TEXT("W_ArenaSlashLoader class loaded"), SlashLoaderClass))
	{
		TestEqual(TEXT("searching preset shows centered ListRefreshStateBox"), ListRefreshStateBox->GetVisibility(), ESlateVisibility::HitTestInvisible);
		TestTrue(TEXT("ListRefreshLoader uses W_ArenaSlashLoader"), ListRefreshLoader->IsA(SlashLoaderClass));
	}
	TestNull(TEXT("DeploySlash0 decorative mark removed"), Browser->GetWidgetFromName(TEXT("DeploySlash0")));
	TestNull(TEXT("FooterSlash0 decorative mark removed"), Browser->GetWidgetFromName(TEXT("FooterSlash0")));
	for (int32 Index = 0; Index < 3; ++Index)
	{
		const FString Name = FString::Printf(TEXT("HeaderSlash%d"), Index);
		TestNull(Name + TEXT(" decorative mark removed"), Browser->GetWidgetFromName(*Name));
	}
	if (FApp::CanEverRender())
	{
		ArenaFrontEndMenuTests::CapturePreviewIfRendering(Browser, TEXT("browser-searching.png"), 0.0f, true);
	}

	TestTrue(TEXT("empty preset succeeds after searching"), FArenaSessionBrowserDebugCommands::ApplyPreset(Browser, TEXT("empty")));
	TestEqual(TEXT("empty preset leaves 0 rooms"), List->GetNumItems(), 0);
	TestFalse(TEXT("empty preset unlocks RefreshListAction busy state"), RefreshButton->GetIsBusy());
	if (ListRefreshStateBox)
	{
		TestEqual(TEXT("empty preset collapses centered ListRefreshStateBox"), ListRefreshStateBox->GetVisibility(), ESlateVisibility::Collapsed);
	}
	TestTrue(TEXT("empty preset re-enables QuickJoinAction"), QuickJoinButton->GetIsEnabled());
	TestTrue(TEXT("empty preset re-enables HostRoomAction"), HostButton->GetIsEnabled());
	TestFalse(TEXT("empty preset keeps JoinSelectedAction disabled"), JoinButton->IsInteractionEnabled());

	TestFalse(TEXT("unknown preset returns false"), FArenaSessionBrowserDebugCommands::ApplyPreset(Browser, TEXT("does-not-exist")));

	return !HasAnyErrors();
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaFrontEndSlashLoaderVisualsTest, "Arena.UI.FrontEnd.SlashLoaderVisuals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaFrontEndSlashLoaderVisualsTest::RunTest(const FString& Parameters)
{
	ArenaFrontEndMenuTests::FMenuTestContext Context;
	if (!TestTrue(TEXT("Test context initialized"), Context.Initialize(/*bNeedsViewport=*/true)))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	UClass* LoaderClass = LoadClass<UUserWidget>(nullptr, TEXT("/Game/UI/Foundation/Widgets/W_ArenaSlashLoader.W_ArenaSlashLoader_C"));
	if (!TestNotNull(TEXT("W_ArenaSlashLoader class loads"), LoaderClass))
	{
		return false;
	}

	UUserWidget* LoaderWidget = CreateWidget<UUserWidget>(Context.PlayerController, LoaderClass);
	if (!TestNotNull(TEXT("W_ArenaSlashLoader instance created"), LoaderWidget))
	{
		return false;
	}

	TSharedRef<SWidget> LoaderSlate = LoaderWidget->TakeWidget();

	USizeBox* LoaderSizeBox = Cast<USizeBox>(LoaderWidget->GetWidgetFromName(TEXT("LoaderSizeBox")));
	UImage* SlashesImage = Cast<UImage>(LoaderWidget->GetWidgetFromName(TEXT("SlashesImage")));
	if (!TestNotNull(TEXT("LoaderSizeBox exists"), LoaderSizeBox)
		|| !TestNotNull(TEXT("SlashesImage exists"), SlashesImage))
	{
		return false;
	}

	UMaterialInstanceDynamic* Mid = SlashesImage->GetDynamicMaterial();
	if (!TestNotNull(TEXT("SlashesImage dynamic material exists"), Mid))
	{
		return false;
	}

	TestEqual(TEXT("Base material is M_UI_TronSlashLoader"),
		Mid->GetBaseMaterial() ? Mid->GetBaseMaterial()->GetName() : FString(),
		FString(TEXT("M_UI_TronSlashLoader")));

	const FArenaSharedPalette SharedPalette = UArenaUIColorLibrary::GetSharedPalette();
	const FArenaFactionPalette Team1Palette = UArenaUIColorLibrary::GetTeamPalette(1);
	const FArenaFactionPalette Team2Palette = UArenaUIColorLibrary::GetTeamPalette(2);

	auto CheckPaletteColors = [this, Mid](const FString& ContextLabel, const FArenaFactionPalette& Left,
		const FArenaFactionPalette& Right, const FLinearColor& Core)
	{
		auto CheckColor = [this, Mid, &ContextLabel](const TCHAR* Parameter, const FLinearColor& Expected)
		{
			FLinearColor Actual = FLinearColor::Transparent;
			TestTrue(ContextLabel + TEXT(" ") + Parameter,
				Mid->GetVectorParameterValue(FMaterialParameterInfo(Parameter), Actual)
				&& ArenaFrontEndMenuTests::CheckColorClose(Actual, Expected));
		};

		CheckColor(TEXT("LeftColor"), Left.Primary);
		CheckColor(TEXT("RightColor"), Right.Primary);
		CheckColor(TEXT("LeftHighlight"), Left.Highlight);
		CheckColor(TEXT("RightHighlight"), Right.Highlight);
		CheckColor(TEXT("CoreColor"), Core);
	};

	CheckPaletteColors(TEXT("Default opposing arcs"), Team1Palette, Team2Palette, SharedPalette.Text);

	float WidthPx = 0.0f;
	float HeightPx = 0.0f;
	float Speed = 0.0f;
	float TimeOffset = 0.0f;
	TestTrue(TEXT("Default mark has a square layout"),
		Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("WidthPx")), WidthPx)
		&& Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("HeightPx")), HeightPx)
		&& WidthPx > 0.0f && FMath::IsNearlyEqual(WidthPx, HeightPx));
	TestTrue(TEXT("Default rotation lasts 1.2 seconds"),
		Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Speed")), Speed) && FMath::IsNearlyEqual(Speed, 1.0f / 1.2f, 0.001f));
	TestTrue(TEXT("Default rotation starts at zero phase"),
		Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("TimeOffset")), TimeOffset) && FMath::IsNearlyZero(TimeOffset, 0.001f));

	// Exercise Blueprint setter functions via UFunction reflection
	auto CallSetTeamId = [this, LoaderWidget](int32 InTeamId)
	{
		UFunction* Fn = LoaderWidget->FindFunction(TEXT("SetTeamId"));
		if (TestNotNull(TEXT("SetTeamId Blueprint function exists"), Fn))
		{
			struct FSetTeamIdParams
			{
				int32 NewTeamId;
			};
			FSetTeamIdParams Params{ InTeamId };
			LoaderWidget->ProcessEvent(Fn, &Params);
		}
	};

	auto CallSetIndicatorSize = [this, LoaderWidget](const FVector2D& InSize)
	{
		UFunction* Fn = LoaderWidget->FindFunction(TEXT("SetIndicatorSize"));
		if (TestNotNull(TEXT("SetIndicatorSize Blueprint function exists"), Fn))
		{
			struct FSetIndicatorSizeParams
			{
				FVector2D NewSize;
			};
			FSetIndicatorSizeParams Params{ InSize };
			LoaderWidget->ProcessEvent(Fn, &Params);
		}
	};

	auto CallSetAnimationSpeed = [this, LoaderWidget](double InSpeed)
	{
		UFunction* Fn = LoaderWidget->FindFunction(TEXT("SetAnimationSpeed"));
		if (TestNotNull(TEXT("SetAnimationSpeed Blueprint function exists"), Fn))
		{
			struct FSetAnimationSpeedParams
			{
				double NewSpeed;
			};
			FSetAnimationSpeedParams Params{ InSpeed };
			LoaderWidget->ProcessEvent(Fn, &Params);
		}
	};

	auto CallSetUseCriticalColor = [this, LoaderWidget](bool bInUseCritical)
	{
		UFunction* Fn = LoaderWidget->FindFunction(TEXT("SetUseCriticalColor"));
		if (TestNotNull(TEXT("SetUseCriticalColor Blueprint function exists"), Fn))
		{
			struct FSetUseCriticalParams
			{
				bool bNewUseCriticalColor;
			};
			FSetUseCriticalParams Params{ bInUseCritical };
			LoaderWidget->ProcessEvent(Fn, &Params);
		}
	};

	CallSetTeamId(1);
	CheckPaletteColors(TEXT("Team 1 Orange"), Team1Palette, Team1Palette, Team1Palette.Core);

	CallSetTeamId(2);
	CheckPaletteColors(TEXT("Team 2 Cyan"), Team2Palette, Team2Palette, Team2Palette.Core);

	FArenaFactionPalette WarningPalette;
	WarningPalette.Primary = SharedPalette.Critical;
	WarningPalette.Highlight = SharedPalette.Critical;
	CallSetUseCriticalColor(true);
	CheckPaletteColors(TEXT("Critical overrides team"), WarningPalette, WarningPalette, SharedPalette.Text);

	CallSetUseCriticalColor(false);
	CheckPaletteColors(TEXT("Restored from critical"), Team2Palette, Team2Palette, Team2Palette.Core);

	CallSetTeamId(0);
	CheckPaletteColors(TEXT("Restored opposing arcs"), Team1Palette, Team2Palette, SharedPalette.Text);

	// Verify replaced pages and foundation widgets instantiate W_ArenaSlashLoader in their loading slots.
	auto VerifyReplacedSlot = [this, &Context, LoaderClass](const TCHAR* WidgetAssetPath, const TCHAR* SlotWidgetName, bool bCapturePreview = false, const TCHAR* PreviewFileName = nullptr)
	{
		UClass* HostClass = LoadClass<UUserWidget>(nullptr, WidgetAssetPath);
		if (!TestNotNull(FString::Printf(TEXT("Loaded host widget %s"), WidgetAssetPath), HostClass))
		{
			return;
		}

		UUserWidget* HostWidget = CreateWidget<UUserWidget>(Context.PlayerController, HostClass);
		if (!TestNotNull(FString::Printf(TEXT("Created host widget %s"), WidgetAssetPath), HostWidget))
		{
			return;
		}

		TSharedRef<SWidget> HostSlate = HostWidget->TakeWidget();
		UWidget* SlotWidget = HostWidget->GetWidgetFromName(SlotWidgetName);
		if (TestNotNull(FString::Printf(TEXT("%s contains %s"), WidgetAssetPath, SlotWidgetName), SlotWidget))
		{
			const FString Label = FString::Printf(TEXT("%s::%s"), WidgetAssetPath, SlotWidgetName);
			if (TestTrue(Label + TEXT(" is W_ArenaSlashLoader"), SlotWidget->IsA(LoaderClass)))
			{
				UUserWidget* Indicator = CastChecked<UUserWidget>(SlotWidget);
				USizeBox* Box = Cast<USizeBox>(Indicator->GetWidgetFromName(TEXT("LoaderSizeBox")));
				TestTrue(Label + TEXT(" has a square indicator"), Box && Box->GetWidthOverride() > 0.0f
					&& FMath::IsNearlyEqual(Box->GetWidthOverride(), Box->GetHeightOverride()));
				const FNumericProperty* AnimationSpeed = FindFProperty<FNumericProperty>(LoaderClass, TEXT("AnimationSpeed"));
				TestTrue(Label + TEXT(" rotates every 1.2 seconds"), AnimationSpeed && AnimationSpeed->IsFloatingPoint()
					&& FMath::IsNearlyEqual(AnimationSpeed->GetFloatingPointPropertyValue(AnimationSpeed->ContainerPtrToValuePtr<void>(Indicator)), 1.0 / 1.2, 0.001));
			}
		}

		if (bCapturePreview && PreviewFileName && FApp::CanEverRender())
		{
			ArenaFrontEndMenuTests::CapturePreviewIfRendering(HostWidget, PreviewFileName, 0.0f, true);
			if (SlotWidget && FCString::Strcmp(SlotWidgetName, TEXT("LoadingIndicator")) == 0)
			{
				UWidget* Label = HostWidget->GetWidgetFromName(TEXT("LoadingLabel"));
				if (TestNotNull(TEXT("Loading screen caption exists"), Label))
				{
					const FGeometry& IconGeometry = SlotWidget->GetCachedGeometry();
					const FGeometry& LabelGeometry = Label->GetCachedGeometry();
					const FVector2D IconCenter = IconGeometry.LocalToAbsolute(IconGeometry.GetLocalSize() * 0.5);
					const FVector2D LabelCenter = LabelGeometry.LocalToAbsolute(LabelGeometry.GetLocalSize() * 0.5);
					const FGeometry& Screen = HostWidget->GetCachedGeometry();
					const FVector2D ScreenCenter = Screen.LocalToAbsolute(Screen.GetLocalSize() * 0.5);
					TestTrue(TEXT("Loading symbol and caption share the screen centerline"),
						FMath::IsNearlyEqual(IconCenter.X, ScreenCenter.X, 1.0)
						&& FMath::IsNearlyEqual(LabelCenter.X, ScreenCenter.X, 1.0));
					TestTrue(TEXT("Loading symbol sits above its caption without overlap"),
						IconGeometry.LocalToAbsolute(IconGeometry.GetLocalSize()).Y
						<= LabelGeometry.LocalToAbsolute(FVector2D::ZeroVector).Y + 0.5);
				}
			}
		}
	};

	VerifyReplacedSlot(TEXT("/Game/UI/Foundation/Dialogs/W_ProgressDialog.W_ProgressDialog_C"), TEXT("ProgressSpinner"), true, TEXT("progress-dialog-ring.png"));
	VerifyReplacedSlot(TEXT("/Game/UI/Foundation/LoadingScreen/W_ArenaLoadingScreen.W_ArenaLoadingScreen_C"), TEXT("LoadingIndicator"), true, TEXT("loading-screen-ring.png"));
	VerifyReplacedSlot(TEXT("/Game/UI/Menu/Menu/W_ExperienceSelectionScreen.W_ExperienceSelectionScreen_C"), TEXT("ProgressSpinner"));
	VerifyReplacedSlot(TEXT("/Game/UI/Menu/Menu/W_SessionBrowserScreen.W_SessionBrowserScreen_C"), TEXT("ListRefreshLoader"));
	VerifyReplacedSlot(TEXT("/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaTabButton.W_ArenaTabButton_C"), TEXT("BusySpinnerImage"));
	VerifyReplacedSlot(TEXT("/Game/UI/Menu/W_ArenaStartup.W_ArenaStartup_C"), TEXT("LoadingSpinnerImage"));
	VerifyReplacedSlot(TEXT("/Game/UI/Menu/W_MainMenu.W_MainMenu_C"), TEXT("LinkBusySpinner"));
	VerifyReplacedSlot(TEXT("/Game/UI/Menu/Lobby/W_LobbyPlayerList.W_LobbyPlayerList_C"), TEXT("GuestWaitSpinner"), true, TEXT("lobby-ring.png"));
	VerifyReplacedSlot(TEXT("/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaMenuNavBlade.W_ArenaMenuNavBlade_C"), TEXT("BusySpinnerImage"));
	VerifyReplacedSlot(TEXT("/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaGhostButton.W_ArenaGhostButton_C"), TEXT("BusySpinnerImage"));
	VerifyReplacedSlot(TEXT("/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaIconButton.W_ArenaIconButton_C"), TEXT("BusySpinnerImage"));
	VerifyReplacedSlot(TEXT("/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaTronButton.W_ArenaTronButton_C"), TEXT("BusySpinnerImage"));
	VerifyReplacedSlot(TEXT("/Game/UI/Foundation/Widgets/W_ProgressSpinner.W_ProgressSpinner_C"), TEXT("Spinner"));
	VerifyReplacedSlot(TEXT("/Game/UI/Foundation/LoadingScreen/W_LoadingScreenReasonDebugText.W_LoadingScreenReasonDebugText_C"), TEXT("LoadingImage"));

	CallSetIndicatorSize(FVector2D(160.0, 50.0));
	TestTrue(TEXT("SetIndicatorSize updates WidthPx to 160"),
		Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("WidthPx")), WidthPx) && FMath::IsNearlyEqual(WidthPx, 160.0f, 0.01f));
	TestTrue(TEXT("SetIndicatorSize updates HeightPx to 50"),
		Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("HeightPx")), HeightPx) && FMath::IsNearlyEqual(HeightPx, 50.0f, 0.01f));

	CallSetAnimationSpeed(0.0);
	TestTrue(TEXT("SetAnimationSpeed updates Speed to 0"),
		Mid->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Speed")), Speed) && FMath::IsNearlyEqual(Speed, 0.0f, 0.001f));

	if (FApp::CanEverRender())
	{
		// Use a 100px mark to sample positions in the design's 100-unit coordinate space.
		constexpr int32 Side = 100;
		constexpr int32 Padding = 12;
		constexpr int32 Extent = Side + Padding * 2;
		CallSetIndicatorSize(FVector2D(Side, Side));
		UBorder* Backdrop = NewObject<UBorder>(LoaderWidget);
		Backdrop->SetBrushColor(SharedPalette.Background);
		Backdrop->SetPadding(FMargin(Padding));
		Backdrop->SetHorizontalAlignment(HAlign_Center);
		Backdrop->SetVerticalAlignment(VAlign_Center);
		Backdrop->SetContent(LoaderWidget);
		TSharedRef<SWidget> PreviewSlate = Backdrop->TakeWidget();

		const FVector2D DrawSize(Extent, Extent);
		UTextureRenderTarget2D* RenderTarget = FWidgetRenderer::CreateTargetFor(DrawSize, TF_Bilinear, false);
		if (!TestNotNull(TEXT("RenderTarget created for ring loader"), RenderTarget))
		{
			return false;
		}

		FWidgetRenderer Renderer(false, true);
		Renderer.DrawWidget(RenderTarget, PreviewSlate, DrawSize, 0.0f);
		FlushRenderingCommands();
		FAssetCompilingManager::Get().FinishAllCompilation();
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}

		TArray<FColor> Pixels;
		auto CapturePhase = [&](float Phase, const TCHAR* FileName)
		{
			Mid->SetScalarParameterValue(TEXT("TimeOffset"), Phase);
			Renderer.DrawWidget(RenderTarget, PreviewSlate, DrawSize, 0.0f);
			FlushRenderingCommands();
			FTextureRenderTargetResource* Resource = RenderTarget->GameThread_GetRenderTargetResource();
			Pixels.Reset();
			if (!Resource || !Resource->ReadPixels(Pixels) || Pixels.Num() != Extent * Extent)
			{
				AddError(FString::Printf(TEXT("Could not read ring at phase %.3f"), Phase));
				Pixels.Init(FColor::Black, Extent * Extent);
				return;
			}

			ArenaFrontEndMenuTests::SavePreviewPng(FileName, RenderTarget, Pixels);
		};

		auto Sample = [&Pixels](int32 X, int32 Y)
		{
			return Pixels[(Padding + Y) * Extent + Padding + X];
		};
		auto IsCore = [](FColor Pixel)
		{
			return Pixel.R > 135 && Pixel.G > 135 && Pixel.B > 135;
		};
		auto IsOrange = [](FColor Pixel)
		{
			return Pixel.R > 150 && Pixel.R > Pixel.B + 50;
		};
		auto IsCyan = [](FColor Pixel)
		{
			return Pixel.B > 150 && Pixel.B > Pixel.R + 50;
		};

		auto IsDark = [](FColor Pixel)
		{
			return Pixel.R < 80 && Pixel.G < 80 && Pixel.B < 80;
		};

		CapturePhase(0.0f, TEXT("ring-start.png"));
		TestTrue(TEXT("Orange starts left of cyan"), IsOrange(Sample(12, 50)) && IsCyan(Sample(87, 50)));
		TestTrue(TEXT("Ring center and opposite gaps remain open"),
			IsDark(Sample(50, 50)) && IsDark(Sample(50, 12)) && IsDark(Sample(49, 87)));
		TestTrue(TEXT("Both leading ends glow"), IsCore(Sample(40, 13)) && IsCore(Sample(59, 86)));
		const FColor OrangeTail = Sample(40, 86);
		const FColor CyanTail = Sample(59, 13);
		TestTrue(TEXT("Trailing ends fade without losing their colors"),
			OrangeTail.R > OrangeTail.B + 20 && OrangeTail.R < 130
			&& CyanTail.B > CyanTail.R + 20 && CyanTail.B < 130);

		// Normalize the radial intensity by its peak to distinguish taper from fading.
		auto MeasureWidth = [&Sample](bool bOrange, double Angle)
		{
			const double Radians = FMath::DegreesToRadians(Angle);
			int32 Total = 0;
			int32 Peak = 0;
			for (int32 Radius = 26; Radius < 49; ++Radius)
			{
				const int32 X = FMath::FloorToInt(50.0 - (Radius + 0.5) * FMath::Cos(Radians));
				const int32 Y = FMath::FloorToInt(50.0 + (Radius + 0.5) * FMath::Sin(Radians));
				const int32 Intensity = bOrange ? Sample(X, Y).R : Sample(Side - 1 - X, Side - 1 - Y).B;
				Total += Intensity;
				Peak = FMath::Max(Peak, Intensity);
			}
			return static_cast<float>(Total) / FMath::Max(Peak, 1);
		};
		for (const bool bOrange : { true, false })
		{
			const float HeadWidth = MeasureWidth(bOrange, -52.0);
			const float MiddleWidth = MeasureWidth(bOrange, 0.0);
			const float TailWidth = MeasureWidth(bOrange, 52.0);
			TestTrue(FString::Printf(TEXT("%s arc tapers from head to tail (%.1f, %.1f, %.1f px)"),
				bOrange ? TEXT("Orange") : TEXT("Cyan"), HeadWidth, MiddleWidth, TailWidth),
				HeadWidth > MiddleWidth + 0.5f && MiddleWidth > TailWidth + 0.5f && TailWidth > 1.0f && MiddleWidth < 7.0f);
		}

		const TArray<FColor> FirstFrame = Pixels;
		CapturePhase(0.25f, TEXT("ring-quarter.png"));
		TestTrue(TEXT("Quarter turn carries orange clockwise to the top and cyan to the bottom"),
			IsOrange(Sample(50, 12)) && IsCyan(Sample(49, 87)));
		TestTrue(TEXT("Leading glow rotates with the two arcs"), IsCore(Sample(86, 40)) && IsCore(Sample(13, 59)));
		TestTrue(TEXT("Gaps rotate to the sides"), IsDark(Sample(12, 50)) && IsDark(Sample(87, 49)));
		CapturePhase(0.5f, TEXT("ring-half.png"));
		TestTrue(TEXT("Half turn exchanges the two arc colors"), IsCyan(Sample(12, 50)) && IsOrange(Sample(87, 50)));
		CapturePhase(1.0f, TEXT("ring-loop.png"));
		TestTrue(TEXT("One full rotation rejoins the first frame"), Pixels == FirstFrame);

		for (const int32 IndicatorSide : { 16, 24 })
		{
			CallSetIndicatorSize(FVector2D(IndicatorSide, IndicatorSide));
			CapturePhase(0.41f, *FString::Printf(TEXT("ring-%dpx.png"), IndicatorSide));
			TestTrue(FString::Printf(TEXT("%dpx mark preserves both arc colors"), IndicatorSide),
				Pixels.ContainsByPredicate(IsOrange) && Pixels.ContainsByPredicate(IsCyan));
		}
		CallSetIndicatorSize(FVector2D(Side, Side));

		CallSetTeamId(1);
		CapturePhase(0.0f, TEXT("ring-team1.png"));
		TestTrue(TEXT("Team 1 renders two orange arcs"), IsOrange(Sample(12, 50)) && IsOrange(Sample(87, 50)));
		CallSetTeamId(2);
		CapturePhase(0.0f, TEXT("ring-team2.png"));
		TestTrue(TEXT("Team 2 renders two cyan arcs"), IsCyan(Sample(12, 50)) && IsCyan(Sample(87, 50)));
		CallSetUseCriticalColor(true);
		CapturePhase(0.0f, TEXT("ring-critical.png"));
		const FColor Critical = SharedPalette.Critical.ToFColor(false);
		for (const int32 X : { 12, 87 })
		{
			const FColor Actual = Sample(X, 50);
			TestTrue(FString::Printf(TEXT("Critical color overrides team at X=%d"), X),
				FMath::Abs(Actual.R - Critical.R) <= 3 && FMath::Abs(Actual.G - Critical.G) <= 3
				&& FMath::Abs(Actual.B - Critical.B) <= 3);
		}
	}

	return !HasAnyErrors();
}

#endif
