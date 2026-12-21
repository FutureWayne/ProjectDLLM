// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && COMMONUSER_OSSV1

#include "CommonActivatableWidget.h"
#include "CommonButtonBase.h"
#include "CommonInputSubsystem.h"
#include "CommonSessionSubsystem.h"
#include "Components/DynamicEntryBox.h"
#include "Components/ListView.h"
#include "Components/TextBlock.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Input/Events.h"
#include "Messaging/CommonGameDialog.h"
#include "Messaging/CommonMessagingSubsystem.h"
#include "Messaging/CommonProgressDialog.h"
#include "Misc/AutomationTest.h"
#include "OnlineSubsystemUtils.h"
#include "PrimaryGameLayout.h"
#include "Tests/ArenaSettingsClientTests.h"
#include "UI/ArenaButtonBase.h"
#include "UI/ArenaConfirmationScreen.h"
#include "UI/ArenaMainMenuWidget.h"
#include "UI/ArenaStartupWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Widgets/SWindow.h"

namespace ArenaSessionProgressTests
{
	void PressKey(const FKey& Key)
	{
		const FKeyEvent Event(Key, FModifierKeysState(), 0, false, 0, 0);
		FSlateApplication::Get().ProcessKeyDownEvent(Event);
		FSlateApplication::Get().ProcessKeyUpEvent(Event);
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
		ECancelMethod CancelMethod;
		const TCHAR* Action;
		const TCHAR* Title;
		const TCHAR* InitialStatus;
		bool bPressEnter = false;
	};

	constexpr FProgressCase Cases[] =
	{
		{ERequest::Host, ECancelMethod::Button, TEXT("HostRoomAction"), TEXT("HOST GAME"), TEXT("Creating a public room")},
		{ERequest::Join, ECancelMethod::Button, TEXT("JoinSelectedAction"), TEXT("JOIN SESSION"), TEXT("Joining the selected room")},
		{ERequest::QuickPlay, ECancelMethod::Escape, TEXT("QuickJoinAction"), TEXT("QUICK JOIN"), TEXT("Searching for an open room")},
		{ERequest::Join, ECancelMethod::Escape, TEXT("JoinSelectedAction"), TEXT("JOIN SESSION"), TEXT("Joining the selected room"), true},
		{ERequest::QuickPlay, ECancelMethod::BeforeRouting, TEXT("QuickJoinAction"), TEXT("QUICK JOIN"), TEXT("Searching for an open room")}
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
			if (!Input || !Sessions.IsValid() || !Layer.IsValid() || !List.IsValid())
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
				UWidget* CancelButton = Leaf->GetWidgetFromName(TEXT("CancelButton"));
				Test->TestTrue(TEXT("Cancel has focus after input routing"),
					CancelButton && (CancelButton->HasAnyUserFocus() || CancelButton->HasFocusedDescendants()));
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
			if (CaseIndex > 0)
			{
				const FProgressCase& Previous = Cases[CaseIndex - 1];
				UWidget* Target = Browser->GetWidgetFromName(Previous.Action);
				Test->TestTrue(TEXT("Focus returns to the initiating action"), Target && Browser->GetDesiredFocusTarget() == Target);
				if (Previous.Request == ERequest::Join)
				{
					Test->TestTrue(TEXT("Cancelled join keeps the selected room"), List->GetSelectedItem() == Room.Get());
				}
			}
			if (CaseIndex == UE_ARRAY_COUNT(Cases))
			{
				return true;
			}
			StartRequest();
			UCommonActivatableWidget* Modal = Layer->GetActiveWidget();
			if (!Test->TestTrue(TEXT("Shared progress dialog opened"), Modal && Modal->IsA<UCommonProgressDialog>()
				&& Modal->GetClass()->GetName() == TEXT("W_ProgressDialog_C")))
			{
				Sessions->CleanUpSessions();
				return true;
			}
			CheckProgress(*Modal);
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
				PressKey(EKeys::Escape);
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
		void CheckProgress(UCommonActivatableWidget& Modal)
		{
			const FProgressCase& Step = Cases[CaseIndex];
			const UTextBlock* Title = Cast<UTextBlock>(Modal.GetWidgetFromName(TEXT("ProgressTitle")));
			const UTextBlock* Status = Cast<UTextBlock>(Modal.GetWidgetFromName(TEXT("ProgressStatus")));
			// Compare source text so the stage assertions also run on localized clients.
			Test->TestTrue(TEXT("Action title"), Title && Title->GetText().BuildSourceString() == Step.Title);
			Test->TestTrue(TEXT("Initial session stage"), Status && Status->GetText().BuildSourceString() == Step.InitialStatus);
			Test->TestNotNull(TEXT("Indeterminate progress rail"), Modal.GetWidgetFromName(TEXT("ProgressRail")));
			Test->TestNotNull(TEXT("Shared spinner"), Modal.GetWidgetFromName(TEXT("ProgressSpinner")));
			const UCommonButtonBase* CancelButton = Cast<UCommonButtonBase>(Modal.GetWidgetFromName(TEXT("CancelButton")));
			Test->TestTrue(TEXT("Cancel is a focusable target"), CancelButton && CancelButton->IsFocusable() && Modal.GetDesiredFocusTarget() == CancelButton);
			if (!Status || !Title) { return; }

			// Simulate later stages without requiring a LAN peer or initiating travel.
			const bool bJoining = Step.Request == ERequest::Join || (Step.Request == ERequest::QuickPlay && Step.CancelMethod == ECancelMethod::Escape);
			if (Step.Request == ERequest::QuickPlay)
			{
				Sessions->OnSessionProgress.Broadcast(bJoining ? ECommonSessionProgress::Joining : ECommonSessionProgress::Creating);
				Test->TestEqual(TEXT("Quick play explains its handoff"), Status->GetText().BuildSourceString(),
					FString(bJoining ? TEXT("Joining a room") : TEXT("No open rooms found. Creating a room.")));
			}
			Sessions->OnSessionProgress.Broadcast(bJoining ? ECommonSessionProgress::Connecting : ECommonSessionProgress::StartingLobby);
			const TCHAR* LobbyStatus = Step.Request == ERequest::Host ? TEXT("Starting the lobby") : TEXT("No open rooms found. Starting a new lobby.");
			Test->TestEqual(TEXT("Travel stage"), Status->GetText().BuildSourceString(), FString(bJoining ? TEXT("Connecting to the server") : LobbyStatus));
			Test->TestTrue(TEXT("All stages keep the original modal and title"),
				Layer->GetActiveWidget() == &Modal && Title->GetText().BuildSourceString() == Step.Title);
		}

		void OpenBrowser(UCommonActivatableWidget& Leaf)
		{
			if (UArenaStartupWidget* Startup = Cast<UArenaStartupWidget>(&Leaf))
			{
				Startup->RequestStartGame();
			}
			else if (UArenaConfirmationScreen* Dialog = Cast<UArenaConfirmationScreen>(&Leaf))
			{
				ArenaSettingsClientTests::ConfirmInitialLanguage(*Dialog, *Test);
			}
			else if (UArenaMainMenuWidget* Menu = Cast<UArenaMainMenuWidget>(&Leaf))
			{
				if (!bOpeningBrowser)
				{
					bOpeningBrowser = true;
					Menu->RequestBrowseServers();
				}
			}
			else if (Leaf.GetClass()->GetName() == TEXT("W_SessionBrowserScreen_C"))
			{
				Browser = &Leaf;
				List = Cast<UListView>(Leaf.GetWidgetFromName(TEXT("ListView")));
				Sessions = Leaf.GetGameInstance()->GetSubsystem<UCommonSessionSubsystem>();
				Backend = Online::GetSessionInterface(Leaf.GetWorld());
				UPrimaryGameLayout* Layout = UPrimaryGameLayout::GetPrimaryGameLayout(Leaf.GetOwningLocalPlayer());
				Layer = Layout ? Layout->GetLayerWidget(FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Modal"))) : nullptr;
				Test->TestTrue(TEXT("Fresh browser with a modal layer and no active game session"),
					List.IsValid() && Sessions.IsValid() && Layer.IsValid() && Backend.IsValid() && !Backend->GetNamedSession(NAME_GameSession));
			}
		}

		void Click(UUserWidget& Screen, FName Action)
		{
			UCommonButtonBase* Button = Cast<UCommonButtonBase>(Screen.GetWidgetFromName(Action));
			if (Test->TestNotNull(Action.ToString(), Button))
			{
				Button->ProcessEvent(Button->FindFunctionChecked(TEXT("HandleButtonClicked")), nullptr);
			}
		}

		void StartRequest()
		{
			// NULL completes create/join inline. Withhold just that notification to keep travel
			// pending while exercising the real progress widgets, cancellation and cleanup.
			if (Cases[CaseIndex].Request == ERequest::Host)
			{
				TGuardValue<FOnCreateSessionComplete> Guard(Backend->OnCreateSessionCompleteDelegates, FOnCreateSessionComplete());
				Click(*Browser.Get(), TEXT("HostRoomAction"));
				const FNamedOnlineSession* Hosted = Backend->GetNamedSession(NAME_GameSession);
				if (Test->TestNotNull(TEXT("Host supplies a real NULL session for joining"), Hosted))
				{
					Room.Reset(NewObject<UCommonSession_SearchResult>());
					Room->Result.Session = *Hosted;
					Room->Result.Session.NumOpenPublicConnections = 1;
				}
			}
			else if (Cases[CaseIndex].Request == ERequest::Join)
			{
				TGuardValue<FOnJoinSessionComplete> Guard(Backend->OnJoinSessionCompleteDelegates, FOnJoinSessionComplete());
				if (!List->GetListItems().Contains(Room.Get()))
				{
					List->AddItem(Room.Get());
					List->SetSelectedItem(Room.Get());
				}
				if (Cases[CaseIndex].bPressEnter)
				{
					List->SetKeyboardFocus();
					PressKey(EKeys::Enter);
				}
				else
				{
					Click(*Browser.Get(), TEXT("JoinSelectedAction"));
				}
			}
			else
			{
				Click(*Browser.Get(), TEXT("QuickJoinAction"));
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
				Click(Modal, TEXT("CancelButton"));
			}
			else
			{
				PressKey(EKeys::Escape);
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
		bool bOpeningBrowser = false;
		bool bWaitingForModal = false;
		TWeakObjectPtr<UCommonActivatableWidget> Browser;
		TWeakObjectPtr<UListView> List;
		TWeakObjectPtr<UCommonActivatableWidgetContainerBase> Layer;
		TWeakObjectPtr<UCommonSessionSubsystem> Sessions;
		IOnlineSessionPtr Backend;
		TStrongObjectPtr<UCommonSession_SearchResult> Room;
	};

	class FCheckStartupErrorModalInput : public IAutomationLatentCommand
	{
	public:
		explicit FCheckStartupErrorModalInput(FAutomationTestBase* InTest)
			: Test(InTest)
		{
		}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				Test->AddError(FString::Printf(TEXT("Timed out during startup error modal input check at stage %d"), static_cast<int32>(Stage)));
				return true;
			}

			UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
			ULocalPlayer* Player = World ? World->GetFirstLocalPlayerFromController() : nullptr;
			UCommonUIActionRouterBase* Router = Player ? Player->GetSubsystem<UCommonUIActionRouterBase>() : nullptr;
			UPrimaryGameLayout* Layout = Player ? UPrimaryGameLayout::GetPrimaryGameLayout(Player) : nullptr;
			if (!Router || !Layout)
			{
				return false;
			}

			UCommonActivatableWidgetContainerBase* MenuLayer = Layout->GetLayerWidget(FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Menu")));
			UCommonActivatableWidgetContainerBase* ModalLayer = Layout->GetLayerWidget(FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Modal")));
			UCommonMessagingSubsystem* Messaging = Player->GetSubsystem<UCommonMessagingSubsystem>();
			if (!MenuLayer || !ModalLayer || !Messaging)
			{
				return false;
			}

			UCommonActivatableWidget* Leaf = Router->GetLeafmostActivatableWidget();
			switch (Stage)
			{
				case EStage::WaitForStartup:
				{
					UArenaStartupWidget* ActiveStartup = Cast<UArenaStartupWidget>(Leaf);
					if (!ActiveStartup || ActiveStartup->GetStartupSnapshot().State != EArenaStartupState::WaitingForInput)
					{
						return false;
					}

					Startup = ActiveStartup;
					LastDialogResult = ECommonMessagingResult::Unknown;
					CallbackCount = 0;
					UCommonGameDialogDescriptor* Descriptor = UCommonGameDialogDescriptor::CreateConfirmationOk(
						FText::FromString(TEXT("Lobby Closed")),
						FText::FromString(TEXT("The host left the lobby. The room has been closed.")));
					Messaging->ShowError(Descriptor, FCommonMessagingResultDelegate::CreateLambda([this](ECommonMessagingResult Result)
					{
						LastDialogResult = Result;
						++CallbackCount;
					}));
					Stage = EStage::WaitForEnterModal;
					return false;
				}

				case EStage::WaitForEnterModal:
				{
					UArenaConfirmationScreen* ErrorModal = Cast<UArenaConfirmationScreen>(ModalLayer->GetActiveWidget());
					if (!ErrorModal || Leaf != ErrorModal)
					{
						return false;
					}

					UWidget* OkButton = FindFirstModalButton(*ErrorModal);
					if (!OkButton || !(OkButton->HasAnyUserFocus() || OkButton->HasFocusedDescendants()))
					{
						return false;
					}

					Test->TestEqual(TEXT("Error modal uses shared W_ConfirmationError"),
						ErrorModal->GetClass()->GetName(), FString(TEXT("W_ConfirmationError_C")));
					Test->TestEqual(TEXT("Startup stays in WaitingForInput behind error modal"),
						Startup->GetStartupSnapshot().State, EArenaStartupState::WaitingForInput);

					// First Enter press must dismiss the modal directly without triggering W_ArenaStartup underneath.
					PressKey(EKeys::Enter);

					Test->TestEqual(TEXT("First Enter dismissed W_ConfirmationError with Confirmed"),
						LastDialogResult, ECommonMessagingResult::Confirmed);
					Test->TestEqual(TEXT("Error modal callback fired once on Enter"), CallbackCount, 1);
					Test->TestNull(TEXT("Modal layer is empty immediately after first Enter"), ModalLayer->GetActiveWidget());
					Test->TestEqual(TEXT("Underlying W_ArenaStartup did not start login on modal Enter"),
						Startup->GetStartupSnapshot().State, EArenaStartupState::WaitingForInput);
					Test->TestEqual(TEXT("Menu layer still holds W_ArenaStartup after modal Enter"),
						MenuLayer->GetActiveWidget(), Cast<UCommonActivatableWidget>(Startup.Get()));

					// Push a second error dialog (Lobby Full) to verify clicking OK also works without triggering startup.
					LastDialogResult = ECommonMessagingResult::Unknown;
					CallbackCount = 0;
					UCommonGameDialogDescriptor* FullDescriptor = UCommonGameDialogDescriptor::CreateConfirmationOk(
						FText::FromString(TEXT("Lobby Full")),
						FText::FromString(TEXT("The lobby is full (6/6).")));
					Messaging->ShowError(FullDescriptor, FCommonMessagingResultDelegate::CreateLambda([this](ECommonMessagingResult Result)
					{
						LastDialogResult = Result;
						++CallbackCount;
					}));
					Stage = EStage::WaitForClickModal;
					return false;
				}

				case EStage::WaitForClickModal:
				{
					UArenaConfirmationScreen* ErrorModal = Cast<UArenaConfirmationScreen>(ModalLayer->GetActiveWidget());
					if (!ErrorModal || Leaf != ErrorModal)
					{
						return false;
					}

					UArenaButtonBase* OkButton = FindFirstModalButton(*ErrorModal);
					if (!OkButton)
					{
						return false;
					}

					const FGeometry& ButtonGeometry = OkButton->GetCachedGeometry();
					if (ButtonGeometry.GetLocalSize().IsNearlyZero())
					{
						return false;
					}

					const TSharedPtr<SWidget> OkSlate = OkButton->GetCachedWidget();
					const TSharedPtr<SWindow> TargetWindow = OkSlate.IsValid()
						? FSlateApplication::Get().FindWidgetWindow(OkSlate.ToSharedRef())
						: nullptr;
					if (!TargetWindow.IsValid())
					{
						return false;
					}

					const FVector2D ClickPos = ButtonGeometry.GetAbsolutePositionAtCoordinates(FVector2D(0.5f, 0.5f));
					ClickScreenPosition(*TargetWindow, ClickPos);

					Test->TestEqual(TEXT("Clicking OK dismissed W_ConfirmationError with Confirmed"),
						LastDialogResult, ECommonMessagingResult::Confirmed);
					Test->TestEqual(TEXT("Error modal callback fired once on OK click"), CallbackCount, 1);
					Test->TestNull(TEXT("Modal layer is empty immediately after clicking OK"), ModalLayer->GetActiveWidget());
					Test->TestEqual(TEXT("Underlying W_ArenaStartup did not start login on OK click"),
						Startup->GetStartupSnapshot().State, EArenaStartupState::WaitingForInput);
					Test->TestEqual(TEXT("Menu layer still holds W_ArenaStartup after OK click"),
						MenuLayer->GetActiveWidget(), Cast<UCommonActivatableWidget>(Startup.Get()));

					Stage = EStage::WaitForStartupResume;
					return false;
				}

				case EStage::WaitForStartupResume:
				{
					if (ModalLayer->GetActiveWidget() != nullptr || Leaf != Startup.Get())
					{
						return false;
					}

					// After modal dismissal, normal startup screen input must still enter the main menu.
					PressKey(EKeys::Enter);
					Test->TestNotEqual(TEXT("Normal Enter on unobstructed startup leaves WaitingForInput"),
						Startup->GetStartupSnapshot().State, EArenaStartupState::WaitingForInput);
					Stage = EStage::WaitForMainMenu;
					return false;
				}

				case EStage::WaitForMainMenu:
				{
					if (UArenaConfirmationScreen* Dialog = Cast<UArenaConfirmationScreen>(Leaf))
					{
						ArenaSettingsClientTests::ConfirmInitialLanguage(*Dialog, *Test);
						return Test->HasAnyErrors();
					}
					if (Cast<UArenaMainMenuWidget>(Leaf) != nullptr)
					{
						return true;
					}
					return false;
				}
			}

			return true;
		}

	private:
		enum class EStage : uint8
		{
			WaitForStartup,
			WaitForEnterModal,
			WaitForClickModal,
			WaitForStartupResume,
			WaitForMainMenu
		};

		static UArenaButtonBase* FindFirstModalButton(UArenaConfirmationScreen& ErrorModal)
		{
			if (UDynamicEntryBox* ButtonBox = Cast<UDynamicEntryBox>(ErrorModal.GetWidgetFromName(TEXT("EntryBox_Buttons"))))
			{
				const TArray<UUserWidget*>& Entries = ButtonBox->GetAllEntries();
				if (Entries.IsValidIndex(0))
				{
					return Cast<UArenaButtonBase>(Entries[0]);
				}
			}
			return nullptr;
		}

		static void ClickScreenPosition(SWindow& TargetWindow, const FVector2D& ScreenPos)
		{
			FSlateApplication& SlateApp = FSlateApplication::Get();
			const TSet<FKey> EmptyPressedButtons;
			const TSet<FKey> LeftPressedButtons{EKeys::LeftMouseButton};
			const FModifierKeysState NoModifiers;

			const FPointerEvent MoveEvent(0, ScreenPos, ScreenPos, EmptyPressedButtons, EKeys::Invalid, 0.0f, NoModifiers);
			SlateApp.ProcessMouseMoveEvent(MoveEvent, false);

			const FPointerEvent DownEvent(0, ScreenPos, ScreenPos, LeftPressedButtons, EKeys::LeftMouseButton, 0.0f, NoModifiers);
			SlateApp.ProcessMouseButtonDownEvent(TargetWindow.GetNativeWindow(), DownEvent);

			const FPointerEvent UpEvent(0, ScreenPos, ScreenPos, EmptyPressedButtons, EKeys::LeftMouseButton, 0.0f, NoModifiers);
			SlateApp.ProcessMouseButtonUpEvent(UpEvent);
		}

		FAutomationTestBase* Test;
		const double Deadline = FPlatformTime::Seconds() + 30.0;
		EStage Stage = EStage::WaitForStartup;
		TWeakObjectPtr<UArenaStartupWidget> Startup;
		ECommonMessagingResult LastDialogResult = ECommonMessagingResult::Unknown;
		int32 CallbackCount = 0;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaStartupErrorModalInputTest, "Arena.UI.FrontEnd.StartupErrorModalInput",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FArenaStartupErrorModalInputTest::RunTest(const FString& Parameters)
{
	IOnlineSubsystem* OnlineSubsystem = IOnlineSubsystem::Get();
	if (!TestTrue(TEXT("Run in a standalone client with the NULL online subsystem"),
		OnlineSubsystem && OnlineSubsystem->GetSubsystemName() == TEXT("NULL")))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(ArenaSessionProgressTests::FCheckStartupErrorModalInput(this));
	return true;
}

#endif
