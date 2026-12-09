// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetCompilingManager.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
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
#include "UI/ArenaPauseMenuWidget.h"
#include "UI/ArenaUIColorLibrary.h"

namespace ArenaPauseMenuTests
{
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaPauseMenuLifecycleTest, "Arena.UI.Hud.PauseMenuLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaPauseMenuLifecycleTest::RunTest(const FString& Parameters)
{
	UGameInstance* GameInstance = NewObject<UGameInstance>(GEngine);
	if (!TestNotNull(TEXT("Standalone GameInstance created"), GameInstance))
	{
		return false;
	}

	GameInstance->InitializeStandalone();
	UWorld* World = GameInstance->GetWorld();
	if (!TestNotNull(TEXT("Test world created"), World))
	{
		GameInstance->Shutdown();
		return false;
	}

	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();

	ON_SCOPE_EXIT
	{
		GameInstance->Shutdown();
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};

	APlayerController* PlayerController = World->SpawnActor<APlayerController>();
	ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("PlayerController spawned"), PlayerController)
		|| !TestNotNull(TEXT("LocalPlayer created"), LocalPlayer))
	{
		return false;
	}

	GameInstance->AddLocalPlayer(LocalPlayer, FPlatformUserId::CreateFromInternalId(0));
	PlayerController->SetPlayer(LocalPlayer);

	UClass* PauseClass = LoadClass<UArenaPauseMenuWidget>(nullptr, TEXT("/Game/UI/Hud/W_ArenaGamePauseMenu.W_ArenaGamePauseMenu_C"));
	if (!TestNotNull(TEXT("W_ArenaGamePauseMenu loads as UArenaPauseMenuWidget"), PauseClass))
	{
		return false;
	}

	UArenaPauseMenuWidget* PauseMenu = CreateWidget<UArenaPauseMenuWidget>(PlayerController, PauseClass);
	if (!TestNotNull(TEXT("W_ArenaGamePauseMenu instance created"), PauseMenu))
	{
		return false;
	}

	const TOptional<FUIInputConfig> InputConfig = PauseMenu->GetDesiredInputConfig();
	TestTrue(TEXT("PauseMenu provides explicit Menu input config"),
		InputConfig.IsSet() && InputConfig->GetInputMode() == ECommonInputMode::Menu);

	PauseMenu->TakeWidget();
	PauseMenu->ActivateWidget();

	const FArenaSharedPalette SharedPalette = UArenaUIColorLibrary::GetSharedPalette();
	const FLinearColor Team1Primary = UArenaUIColorLibrary::GetTeamColor(1, EArenaFactionColorRole::Primary);
	const FLinearColor Team2Primary = UArenaUIColorLibrary::GetTeamColor(2, EArenaFactionColorRole::Primary);

	UArenaMenuNavButton* ResumeButton = Cast<UArenaMenuNavButton>(PauseMenu->GetWidgetFromName(TEXT("ResumeButton")));
	UArenaMenuNavButton* SettingsButton = Cast<UArenaMenuNavButton>(PauseMenu->GetWidgetFromName(TEXT("SettingsButton")));
	UArenaMenuNavButton* LeaveMatchButton = Cast<UArenaMenuNavButton>(PauseMenu->GetWidgetFromName(TEXT("LeaveMatchButton")));
	UArenaMenuNavButton* QuitGameButton = Cast<UArenaMenuNavButton>(PauseMenu->GetWidgetFromName(TEXT("QuitGameButton")));

	TestNotNull(TEXT("ResumeButton exists"), ResumeButton);
	TestNotNull(TEXT("SettingsButton exists"), SettingsButton);
	TestNotNull(TEXT("LeaveMatchButton exists"), LeaveMatchButton);
	TestNotNull(TEXT("QuitGameButton exists"), QuitGameButton);

	if (ResumeButton)
	{
		TestFalse(TEXT("ResumeButton is non-destructive"), ResumeButton->GetIsDestructive());
		TestEqual(TEXT("Default focus target is ResumeButton"), PauseMenu->GetDesiredFocusTarget(), Cast<UWidget>(ResumeButton));
	}

	if (SettingsButton)
	{
		TestFalse(TEXT("SettingsButton is non-destructive"), SettingsButton->GetIsDestructive());
	}

	if (LeaveMatchButton)
	{
		TestFalse(TEXT("LeaveMatchButton is non-destructive"), LeaveMatchButton->GetIsDestructive());
	}

	if (QuitGameButton)
	{
		TestTrue(TEXT("QuitGameButton is flagged destructive"), QuitGameButton->GetIsDestructive());
		if (UImage* QuitFrame = Cast<UImage>(QuitGameButton->GetWidgetFromName(TEXT("FrameImage"))))
		{
			if (UMaterialInstanceDynamic* Mid = QuitFrame->GetDynamicMaterial())
			{
				FLinearColor ColorValue = FLinearColor::Transparent;
				TestTrue(TEXT("QuitGameButton OuterRailColor uses Shared.Critical"),
					Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("OuterRailColor")), ColorValue)
					&& ArenaPauseMenuTests::CheckColorClose(ColorValue, SharedPalette.Critical));
				TestFalse(TEXT("QuitGameButton OuterRailColor is not Team 1 Orange"),
					ArenaPauseMenuTests::CheckColorClose(ColorValue, Team1Primary));
			}
		}
	}

	if (UImage* Vignette = Cast<UImage>(PauseMenu->GetWidgetFromName(TEXT("DarkVignetteImage"))))
	{
		if (UMaterialInstanceDynamic* Mid = Vignette->GetDynamicMaterial())
		{
			FLinearColor ColorValue = FLinearColor::Transparent;
			TestTrue(TEXT("DarkVignetteImage BackgroundColor matches Shared.Background"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("BackgroundColor")), ColorValue)
				&& ArenaPauseMenuTests::CheckColorClose(ColorValue, SharedPalette.Background));
		}
	}
	else
	{
		AddError(TEXT("DarkVignetteImage missing from W_ArenaGamePauseMenu"));
	}

	if (UImage* HeaderDivider = Cast<UImage>(PauseMenu->GetWidgetFromName(TEXT("HeaderDividerImage"))))
	{
		if (UMaterialInstanceDynamic* Mid = HeaderDivider->GetDynamicMaterial())
		{
			FLinearColor ColorValue = FLinearColor::Transparent;
			TestTrue(TEXT("HeaderDividerImage Team1Color matches Team 1 Orange Primary"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team1Color")), ColorValue)
				&& ArenaPauseMenuTests::CheckColorClose(ColorValue, Team1Primary));
			TestTrue(TEXT("HeaderDividerImage Team2Color matches Team 2 Cyan Primary"),
				Mid->GetVectorParameterValue(FMaterialParameterInfo(TEXT("Team2Color")), ColorValue)
				&& ArenaPauseMenuTests::CheckColorClose(ColorValue, Team2Primary));
		}
	}
	else
	{
		AddError(TEXT("HeaderDividerImage missing from W_ArenaGamePauseMenu"));
	}

	// Render preview with focused RESUME button over the atmospheric Tron corridor backdrop.
	if (ResumeButton)
	{
		ResumeButton->SetIsSelectable(true);
		ResumeButton->SetIsSelected(true, false);
	}

	if (UClass* MenuClass = LoadClass<UArenaMainMenuWidget>(nullptr, TEXT("/Game/UI/Menu/W_MainMenu.W_MainMenu_C")))
	{
		if (UArenaMainMenuWidget* BackdropMenu = CreateWidget<UArenaMainMenuWidget>(PlayerController, MenuClass))
		{
			BackdropMenu->ActivateWidget();
			if (UOverlay* MenuRoot = Cast<UOverlay>(BackdropMenu->GetWidgetFromName(TEXT("RootOverlay"))))
			{
				if (UOverlaySlot* PauseSlot = MenuRoot->AddChildToOverlay(PauseMenu))
				{
					PauseSlot->SetHorizontalAlignment(HAlign_Fill);
					PauseSlot->SetVerticalAlignment(VAlign_Fill);
				}
				ArenaPauseMenuTests::CapturePreviewIfRendering(BackdropMenu, TEXT("pause-menu-default.png"));
				PauseMenu->RemoveFromParent();
			}
			BackdropMenu->DeactivateWidget();
		}
	}

	if (ResumeButton)
	{
		ResumeButton->SetIsSelected(false, false);
		ResumeButton->SetIsSelectable(false);
	}

	PauseMenu->RequestResume();
	TestFalse(TEXT("RequestResume deactivates the pause menu"), PauseMenu->IsActivated());

	return !HasAnyErrors();
}

#endif
