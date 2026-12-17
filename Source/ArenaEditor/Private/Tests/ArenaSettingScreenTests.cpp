// Copyright Ludens Studio. All Rights Reserved.

#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetTree.h"
#include "CommonActivatableWidget.h"
#include "Components/Border.h"
#include "Components/RetainerBox.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "MovieSceneTrack.h"
#include "Player/ArenaLocalPlayer.h"
#include "UI/ArenaMainMenuWidget.h"
#include "UI/ArenaPauseMenuWidget.h"
#include "WidgetBlueprint.h"
#include "Widgets/SWidget.h"

namespace ArenaSettingScreenTests
{
	UWidgetAnimation* FindBlueprintAnimation(UWidgetBlueprint* WidgetBP, FName AnimName)
	{
		if (!WidgetBP)
		{
			return nullptr;
		}

		for (UWidgetAnimation* Anim : WidgetBP->Animations)
		{
			if (Anim && Anim->GetFName() == AnimName)
			{
				return Anim;
			}
		}

		return nullptr;
	}

	UWidgetAnimation* FindInstanceAnimation(UUserWidget* Widget, FName PropertyName)
	{
		if (!Widget)
		{
			return nullptr;
		}

		if (const FObjectProperty* AnimProperty = FindFProperty<FObjectProperty>(Widget->GetClass(), PropertyName))
		{
			return Cast<UWidgetAnimation>(AnimProperty->GetObjectPropertyValue_InContainer(Widget));
		}

		return nullptr;
	}

	bool CallBoolNoArg(UObject* Object, FName FunctionName)
	{
		if (!Object)
		{
			return false;
		}

		if (UFunction* Function = Object->FindFunction(FunctionName))
		{
			struct FBoolReturnParams
			{
				bool ReturnValue = false;
			};

			FBoolReturnParams Params;
			Object->ProcessEvent(Function, &Params);
			return Params.ReturnValue;
		}

		return false;
	}

	void CallVoidNoArg(UObject* Object, FName FunctionName)
	{
		if (!Object)
		{
			return;
		}

		if (UFunction* Function = Object->FindFunction(FunctionName))
		{
			Object->ProcessEvent(Function, nullptr);
		}
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSettingScreenLifecycleTest, "Arena.UI.FrontEnd.SettingScreenLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaSettingScreenLifecycleTest::RunTest(const FString& Parameters)
{
	using namespace ArenaSettingScreenTests;

	UWidgetBlueprint* PanelBP = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/UI/Settings/W_SettingsPanel.W_SettingsPanel"));
	UWidgetBlueprint* ScreenBP = LoadObject<UWidgetBlueprint>(nullptr, TEXT("/Game/UI/Settings/W_ArenaSettingScreen.W_ArenaSettingScreen"));
	if (!TestNotNull(TEXT("W_SettingsPanel blueprint loads"), PanelBP)
		|| !TestNotNull(TEXT("W_ArenaSettingScreen blueprint loads"), ScreenBP))
	{
		return false;
	}

	auto VerifyAnimationTracks = [this](UWidgetBlueprint* WidgetBP, FName AnimName, float ExpectedDurationSec, const TArray<FName>& ExpectedWidgets)
	{
		UWidgetAnimation* Anim = FindBlueprintAnimation(WidgetBP, AnimName);
		if (!TestNotNull(FString::Printf(TEXT("%s.%s exists"), *WidgetBP->GetName(), *AnimName.ToString()), Anim))
		{
			return;
		}

		TestTrue(FString::Printf(TEXT("%s.%s duration ~ %.3fs"), *WidgetBP->GetName(), *AnimName.ToString(), ExpectedDurationSec),
			FMath::IsNearlyEqual(Anim->GetEndTime(), ExpectedDurationSec, 0.015f));
		TestEqual(FString::Printf(TEXT("%s.%s binding count"), *WidgetBP->GetName(), *AnimName.ToString()),
			Anim->AnimationBindings.Num(), ExpectedWidgets.Num());

		for (const FName WidgetName : ExpectedWidgets)
		{
			const bool bBound = Anim->AnimationBindings.ContainsByPredicate(
				[WidgetName](const FWidgetAnimationBinding& Binding)
				{
					return Binding.WidgetName == WidgetName;
				});
			TestTrue(FString::Printf(TEXT("%s.%s binds %s"), *WidgetBP->GetName(), *AnimName.ToString(), *WidgetName.ToString()), bBound);
		}

		if (const UMovieScene* MovieScene = Anim->GetMovieScene())
		{
			for (const FMovieSceneBinding& Binding : MovieScene->GetBindings())
			{
				for (const UMovieSceneTrack* Track : Binding.GetTracks())
				{
					const bool bIsColorTrack = Track && Track->GetClass()->GetName().Contains(TEXT("ColorTrack"));
					TestFalse(FString::Printf(TEXT("%s.%s avoids hardcoded ColorTrack"), *WidgetBP->GetName(), *AnimName.ToString()), bIsColorTrack);
				}
			}
		}
	};

	VerifyAnimationTracks(PanelBP, TEXT("OnParentScreenActivated"), 0.220f, { TEXT("ListBorder"), TEXT("DetailsSZ") });
	VerifyAnimationTracks(PanelBP, TEXT("OnParentScreenDeactivated"), 0.150f, { TEXT("DetailsSZ"), TEXT("ListBorder") });
	VerifyAnimationTracks(ScreenBP, TEXT("OnActivated"), 0.220f, { TEXT("HeaderBorder"), TEXT("Border_0") });
	VerifyAnimationTracks(ScreenBP, TEXT("OnDeactivated"), 0.150f, { TEXT("Border_0"), TEXT("HeaderBorder") });

	URetainerBox* ListRetainer = PanelBP->WidgetTree ? Cast<URetainerBox>(PanelBP->WidgetTree->FindWidget(TEXT("ListRetainerBox"))) : nullptr;
	if (TestNotNull(TEXT("Settings list has a retainer for the focus outline"), ListRetainer))
	{
		UWidget* ListBorder = PanelBP->WidgetTree->FindWidget(TEXT("ListBorder"));
		UWidget* SettingsList = PanelBP->WidgetTree->FindWidget(TEXT("ListView_Settings"));
		TestTrue(TEXT("The animated list border contains the retainer"), ListBorder && ListRetainer->IsChildOf(ListBorder));
		TestTrue(TEXT("The settings list and focus outline render inside the retainer"), SettingsList && SettingsList->IsChildOf(ListRetainer));
		TestTrue(TEXT("The retainer composites the list and refreshes on invalidation"), ListRetainer->IsRetainRendering() && ListRetainer->IsRenderOnInvalidation());
	}
	TestNotNull(TEXT("W_ArenaSettingScreen includes palette-driven BackdropFallbackBorder"),
		ScreenBP->WidgetTree ? Cast<UBorder>(ScreenBP->WidgetTree->FindWidget(TEXT("BackdropFallbackBorder"))) : nullptr);

	UClass* ScreenClass = ScreenBP->GeneratedClass;
	if (!TestNotNull(TEXT("W_ArenaSettingScreen generated class valid"), ScreenClass))
	{
		return false;
	}

	TestNotNull(TEXT("W_ArenaSettingScreen exposes IsClosing"), ScreenClass->FindFunctionByName(TEXT("IsClosing")));
	TestNotNull(TEXT("W_ArenaSettingScreen exposes BP_OnCloseRequested"), ScreenClass->FindFunctionByName(TEXT("BP_OnCloseRequested")));
	TestNotNull(TEXT("W_ArenaSettingScreen exposes CompleteCloseRequest"), ScreenClass->FindFunctionByName(TEXT("CompleteCloseRequest")));

	// Verify entry SettingsScreenClass CDO references from both MainMenu and PauseMenu point to W_ArenaSettingScreen.
	auto VerifySettingsEntryReference = [this, ScreenClass](UClass* EntryMenuClass, const TCHAR* MenuLabel)
	{
		if (!TestNotNull(FString::Printf(TEXT("%s class loads"), MenuLabel), EntryMenuClass))
		{
			return;
		}

		const FSoftClassProperty* SettingsProperty = FindFProperty<FSoftClassProperty>(EntryMenuClass, TEXT("SettingsScreenClass"));
		if (!TestNotNull(FString::Printf(TEXT("%s exposes SettingsScreenClass"), MenuLabel), SettingsProperty))
		{
			return;
		}

		const FSoftObjectPtr SettingsPath = SettingsProperty->GetPropertyValue_InContainer(EntryMenuClass->GetDefaultObject());
		UClass* ResolvedSettingsClass = Cast<UClass>(SettingsPath.LoadSynchronous());
		TestNotNull(FString::Printf(TEXT("%s SettingsScreenClass resolves"), MenuLabel), ResolvedSettingsClass);
		TestEqual(FString::Printf(TEXT("%s SettingsScreenClass points to W_ArenaSettingScreen"), MenuLabel), ResolvedSettingsClass, ScreenClass);
	};

	UClass* MainMenuClass = LoadClass<UArenaMainMenuWidget>(nullptr, TEXT("/Game/UI/Menu/W_MainMenu.W_MainMenu_C"));
	UClass* PauseMenuClass = LoadClass<UArenaPauseMenuWidget>(nullptr, TEXT("/Game/UI/Hud/W_ArenaGamePauseMenu.W_ArenaGamePauseMenu_C"));
	VerifySettingsEntryReference(MainMenuClass, TEXT("W_MainMenu"));
	VerifySettingsEntryReference(PauseMenuClass, TEXT("W_ArenaGamePauseMenu"));

	// Verify runtime lifecycle, animation start/stop, and synchronous cleanup on programmatic deactivation.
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

	TSharedPtr<SWidget> RetainedSlateScreen;
	ON_SCOPE_EXIT
	{
		RetainedSlateScreen.Reset();

		if (FWorldContext* WorldContext = GameInstance->GetWorldContext())
		{
			if (WorldContext->GameViewport)
			{
				WorldContext->GameViewport->DetachViewportClient();
				WorldContext->GameViewport = nullptr;
			}
		}

		GameInstance->Shutdown();
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};

	APlayerController* PlayerController = World->SpawnActor<APlayerController>();
	UArenaLocalPlayer* LocalPlayer = NewObject<UArenaLocalPlayer>(GEngine);
	if (!TestNotNull(TEXT("PlayerController spawned"), PlayerController)
		|| !TestNotNull(TEXT("ArenaLocalPlayer created"), LocalPlayer))
	{
		return false;
	}

	UGameViewportClient* Viewport = NewObject<UGameViewportClient>(GEngine);
	Viewport->Init(*GameInstance->GetWorldContext(), GameInstance, false);
	GameInstance->GetWorldContext()->GameViewport = Viewport;

	GameInstance->AddLocalPlayer(LocalPlayer, FPlatformUserId::CreateFromInternalId(0));
	PlayerController->SetPlayer(LocalPlayer);

	UCommonActivatableWidget* SettingsScreen = CreateWidget<UCommonActivatableWidget>(PlayerController, ScreenClass);
	if (!TestNotNull(TEXT("W_ArenaSettingScreen instance created"), SettingsScreen))
	{
		return false;
	}

	RetainedSlateScreen = SettingsScreen->TakeWidget();
	UUserWidget* SettingsPanel = Cast<UUserWidget>(SettingsScreen->GetWidgetFromName(TEXT("Settings_Panel")));
	UWidgetAnimation* ScreenEnterAnim = FindInstanceAnimation(SettingsScreen, TEXT("OnActivated"));
	UWidgetAnimation* PanelEnterAnim = FindInstanceAnimation(SettingsPanel, TEXT("OnParentScreenActivated"));
	if (!TestNotNull(TEXT("Settings_Panel child exists"), SettingsPanel)
		|| !TestNotNull(TEXT("Screen OnActivated animation instance exists"), ScreenEnterAnim)
		|| !TestNotNull(TEXT("Panel OnParentScreenActivated animation instance exists"), PanelEnterAnim))
	{
		return false;
	}

	SettingsScreen->ActivateWidget();

	TestTrue(TEXT("SettingsScreen activates cleanly"), SettingsScreen->IsActivated());
	TestFalse(TEXT("IsClosing is false on activation"), CallBoolNoArg(SettingsScreen, TEXT("IsClosing")));
	TestTrue(TEXT("Screen entrance animation starts on ActivateWidget"), SettingsScreen->IsAnimationPlaying(ScreenEnterAnim));
	TestTrue(TEXT("Panel entrance animation starts on ActivateWidget"), SettingsPanel->IsAnimationPlaying(PanelEnterAnim));

	// Calling CompleteCloseRequest when not closing must be a safe no-op.
	CallVoidNoArg(SettingsScreen, TEXT("CompleteCloseRequest"));
	TestTrue(TEXT("CompleteCloseRequest is no-op while not closing"), SettingsScreen->IsActivated());

	// Programmatic deactivation must immediately clear state and stop all screen and panel animations.
	SettingsScreen->DeactivateWidget();
	TestFalse(TEXT("Direct DeactivateWidget deactivates immediately"), SettingsScreen->IsActivated());
	TestFalse(TEXT("Direct DeactivateWidget clears IsClosing"), CallBoolNoArg(SettingsScreen, TEXT("IsClosing")));
	TestFalse(TEXT("Direct DeactivateWidget stops screen OnActivated"), SettingsScreen->IsAnimationPlaying(ScreenEnterAnim));
	TestFalse(TEXT("Direct DeactivateWidget stops all screen animations"), SettingsScreen->IsAnyAnimationPlaying());
	TestFalse(TEXT("Direct DeactivateWidget stops panel OnParentScreenActivated"), SettingsPanel->IsAnimationPlaying(PanelEnterAnim));
	TestFalse(TEXT("Direct DeactivateWidget stops all panel animations"), SettingsPanel->IsAnyAnimationPlaying());

	// Re-activation must cleanly restart animations without stale closing state.
	SettingsScreen->ActivateWidget();
	TestTrue(TEXT("SettingsScreen re-activates cleanly"), SettingsScreen->IsActivated());
	TestFalse(TEXT("IsClosing remains false after re-activation"), CallBoolNoArg(SettingsScreen, TEXT("IsClosing")));
	TestTrue(TEXT("Screen entrance animation restarts on re-activation"), SettingsScreen->IsAnimationPlaying(ScreenEnterAnim));
	TestTrue(TEXT("Panel entrance animation restarts on re-activation"), SettingsPanel->IsAnimationPlaying(PanelEnterAnim));

	SettingsScreen->DeactivateWidget();
	TestFalse(TEXT("Final DeactivateWidget stops all screen animations"), SettingsScreen->IsAnyAnimationPlaying());
	TestFalse(TEXT("Final DeactivateWidget stops all panel animations"), SettingsPanel->IsAnyAnimationPlaying());

	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
