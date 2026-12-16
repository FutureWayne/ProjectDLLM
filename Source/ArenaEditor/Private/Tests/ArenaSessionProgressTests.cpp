// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && COMMONUSER_OSSV1

#include "CommonActivatableWidget.h"
#include "CommonButtonBase.h"
#include "CommonInputSubsystem.h"
#include "CommonSessionSubsystem.h"
#include "CommonUIExtensions.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Misc/AutomationTest.h"
#include "OnlineSubsystemUtils.h"
#include "PrimaryGameLayout.h"
#include "UI/ArenaMainMenuWidget.h"
#include "UI/ArenaStartupWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"

namespace ArenaSessionProgressTests
{
	void PressEscape()
	{
		const FKeyEvent Escape(EKeys::Escape, FModifierKeysState(), 0, false, 0, 0);
		FSlateApplication::Get().ProcessKeyDownEvent(Escape);
		FSlateApplication::Get().ProcessKeyUpEvent(Escape);
	}

	enum class ERequest : uint8
	{
		Host,
		Join,
		QuickPlay
	};

	enum class ECancelMethod : uint8
	{
		Escape,
		Button,
		BeforeRouting
	};

	struct FProgressCase
	{
		ERequest Request;
		const TCHAR* WidgetClass;
		ECancelMethod CancelMethod;
	};

	constexpr FProgressCase Cases[] =
	{
		{ERequest::Host, TEXT("W_SessionHostProgress_C"), ECancelMethod::Escape},
		{ERequest::Join, TEXT("W_SessionJoinProgress_C"), ECancelMethod::Button},
		{ERequest::QuickPlay, TEXT("W_SessionQuickJoinProgress_C"), ECancelMethod::Escape},
		{ERequest::QuickPlay, TEXT("W_SessionQuickJoinProgress_C"), ECancelMethod::BeforeRouting}
	};

	bool HasInputFilters(const UCommonInputSubsystem& Input, bool bExpected)
	{
		return Input.GetInputTypeFilter(ECommonInputType::MouseAndKeyboard) == bExpected
			&& Input.GetInputTypeFilter(ECommonInputType::Gamepad) == bExpected
			&& Input.GetInputTypeFilter(ECommonInputType::Touch) == bExpected;
	}

	class FCheckProgress : public IAutomationLatentCommand
	{
	public:
		explicit FCheckProgress(FAutomationTestBase* InTest)
			: Test(InTest)
		{
		}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				Test->AddError(FString::Printf(TEXT("Timed out waiting for the browser or progress at step %d"), CaseIndex + 1));
				if (bWaitingForModal && Sessions.IsValid())
				{
					Sessions->CleanUpSessions();
				}
				return true;
			}

			UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
			ULocalPlayer* Player = World ? World->GetFirstLocalPlayerFromController() : nullptr;
			UCommonUIActionRouterBase* Router = Player ? Player->GetSubsystem<UCommonUIActionRouterBase>() : nullptr;
			UCommonActivatableWidget* Leaf = Router ? Router->GetLeafmostActivatableWidget() : nullptr;
			if (!Leaf)
			{
				return false;
			}
			if (!Browser.IsValid())
			{
				OpenBrowser(*Leaf);
				return Test->HasAnyErrors();
			}

			UCommonInputSubsystem* Input = UCommonInputSubsystem::Get(Player);
			if (!Input || !Sessions.IsValid() || !Layer.IsValid())
			{
				Test->AddError(TEXT("The browser lost its input, session subsystem or modal layer"));
				return true;
			}
			if (bWaitingForModal)
			{
				if (Leaf != Layer->GetActiveWidget() || !HasInputFilters(*Input, false))
				{
					return false;
				}
				Cancel(*Leaf);
				bWaitingForModal = false;
				++CaseIndex;
				return false;
			}

			if (Sessions->IsSessionBusy() || Layer->GetActiveWidget() || Leaf != Browser.Get())
			{
				return false;
			}
			Test->TestTrue(TEXT("Browser is active and enabled"), Browser->IsActivated() && Browser->GetIsEnabled());
			Test->TestTrue(TEXT("All input restored"), HasInputFilters(*Input, false));
			if (CaseIndex == UE_ARRAY_COUNT(Cases))
			{
				return true;
			}
			StartRequest();
			UCommonActivatableWidget* Modal = Layer->GetActiveWidget();
			const FString ExpectedClass = Cases[CaseIndex].WidgetClass;
			if (!Test->TestTrue(ExpectedClass + TEXT(" opened"), Modal && Modal->GetClass()->GetName() == ExpectedClass))
			{
				Sessions->CleanUpSessions();
				return true;
			}
			if (Cases[CaseIndex].CancelMethod == ECancelMethod::BeforeRouting)
			{
				Sessions->CleanUpSessions();
				Test->TestTrue(TEXT("Early completion releases the input guard immediately"), HasInputFilters(*Input, false));
				++CaseIndex;
				return false;
			}
			if (Router->GetLeafmostActivatableWidget() != Modal)
			{
				Test->TestTrue(TEXT("Input blocked during handoff"), HasInputFilters(*Input, true));
				PressEscape();
			}
			if (!Test->TestTrue(TEXT("Same-frame Back keeps the request and source menu active"),
				Sessions->IsSessionBusy() && Browser->IsActivated() && !Browser->GetIsEnabled()))
			{
				Sessions->CleanUpSessions();
				return true;
			}
			bWaitingForModal = true;
			return false;
		}

	private:
		void OpenBrowser(UCommonActivatableWidget& Leaf)
		{
			if (UArenaStartupWidget* Startup = Cast<UArenaStartupWidget>(&Leaf))
			{
				Startup->RequestStartGame();
			}
			else if (UArenaMainMenuWidget* Menu = Cast<UArenaMainMenuWidget>(&Leaf))
			{
				if (!HostRequest.IsValid())
				{
					HostRequest.Reset(Menu->CreateHostSessionRequest());
					Menu->RequestBrowseServers();
				}
			}
			else if (Leaf.GetClass()->GetName() == TEXT("W_SessionBrowserScreen_C"))
			{
				Browser = &Leaf;
				Sessions = Leaf.GetGameInstance()->GetSubsystem<UCommonSessionSubsystem>();
				Backend = Online::GetSessionInterface(Leaf.GetWorld());
				UPrimaryGameLayout* Layout = UPrimaryGameLayout::GetPrimaryGameLayout(Leaf.GetOwningLocalPlayer());
				Layer = Layout ? Layout->GetLayerWidget(FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Modal"))) : nullptr;
				Test->TestTrue(TEXT("Fresh browser with a modal layer and no active game session"),
					Sessions.IsValid() && Layer.IsValid() && HostRequest.IsValid() && Backend.IsValid() && !Backend->GetNamedSession(NAME_GameSession));
			}
		}

		void StartRequest()
		{
			// NULL completes create/join inline. Withhold just that notification to keep travel
			// pending while exercising the real progress widgets, cancellation and cleanup.
			if (Cases[CaseIndex].Request == ERequest::Host)
			{
				TGuardValue<FOnCreateSessionComplete> Guard(Backend->OnCreateSessionCompleteDelegates, FOnCreateSessionComplete());
				UCommonUIExtensions::HostSessionWithProgress(Browser.Get(), HostRequest.Get(), false);
				const FNamedOnlineSession* Hosted = Backend->GetNamedSession(NAME_GameSession);
				if (Test->TestNotNull(TEXT("Host supplies a real NULL session for joining"), Hosted))
				{
					Room.Reset(NewObject<UCommonSession_SearchResult>());
					Room->Result.Session.OwningUserId = Hosted->OwningUserId;
					Room->Result.Session.SessionInfo = Hosted->SessionInfo;
				}
			}
			else if (Cases[CaseIndex].Request == ERequest::Join)
			{
				TGuardValue<FOnJoinSessionComplete> Guard(Backend->OnJoinSessionCompleteDelegates, FOnJoinSessionComplete());
				UCommonUIExtensions::JoinSessionWithProgress(Browser.Get(), Room.Get());
			}
			else
			{
				UCommonUIExtensions::HostSessionWithProgress(Browser.Get(), HostRequest.Get(), true);
			}
		}

		void Cancel(UCommonActivatableWidget& Modal)
		{
			FString ErrorId;
			TMulticastDelegate<void(const FOnlineResultInformation&)>& CompletionEvent = Cases[CaseIndex].Request == ERequest::Join
				? Sessions->OnJoinSessionCompleteEvent
				: Sessions->OnCreateSessionCompleteEvent;
			const FDelegateHandle Completion = CompletionEvent.AddLambda([&ErrorId](const FOnlineResultInformation& Result)
			{
				ErrorId = Result.ErrorId;
			});
			if (Cases[CaseIndex].CancelMethod == ECancelMethod::Button)
			{
				UCommonButtonBase* Back = Cast<UCommonButtonBase>(Modal.GetWidgetFromName(TEXT("ProgressBack")));
				if (Test->TestNotNull(TEXT("Join progress exposes a cancel button"), Back))
				{
					Back->ProcessEvent(Back->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
				}
			}
			else
			{
				PressEscape();
			}
			CompletionEvent.Remove(Completion);
			if (!Test->TestEqual(Modal.GetName() + TEXT(" reported cancellation"), ErrorId, FString(TEXT("Cancelled"))))
			{
				Sessions->CleanUpSessions();
			}
			Test->TestTrue(TEXT("Cancel immediately re-enables the source menu"), Browser->GetIsEnabled());
		}

		FAutomationTestBase* Test;
		const double Deadline = FPlatformTime::Seconds() + 45.0;
		int32 CaseIndex = 0;
		bool bWaitingForModal = false;
		TWeakObjectPtr<UCommonActivatableWidget> Browser;
		TWeakObjectPtr<UCommonActivatableWidgetContainerBase> Layer;
		TWeakObjectPtr<UCommonSessionSubsystem> Sessions;
		IOnlineSessionPtr Backend;
		TStrongObjectPtr<UCommonSession_HostSessionRequest> HostRequest;
		TStrongObjectPtr<UCommonSession_SearchResult> Room;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaSessionProgressTest, "Arena.UI.FrontEnd.SessionProgress",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FArenaSessionProgressTest::RunTest(const FString& Parameters)
{
	IOnlineSubsystem* OnlineSubsystem = IOnlineSubsystem::Get();
	if (!TestTrue(TEXT("Run in a standalone client with the NULL online subsystem"),
		OnlineSubsystem && OnlineSubsystem->GetSubsystemName() == TEXT("NULL")))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(ArenaSessionProgressTests::FCheckProgress(this));
	return true;
}

#endif
