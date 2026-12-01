// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaStartupWidget.h"

#include "ArenaLogChannels.h"
#include "CommonUIExtensions.h"
#include "CommonUserSubsystem.h"
#include "Components/Widget.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "InputCoreTypes.h"
#include "Input/Events.h"
#include "Misc/App.h"
#include "NativeGameplayTags.h"
#include "UI/ArenaMenuNavButton.h"

#define LOCTEXT_NAMESPACE "ArenaStartupWidget"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UI_LAYER_MENU, "UI.Layer.Menu");

namespace ArenaStartupWidget
{
	FText GetBuildInfoText()
	{
		return FText::Format(LOCTEXT("BuildInfoFormat", "{0} ({1})"),
			FText::FromString(FApp::GetBuildVersion()),
			FText::FromString(LexToString(FApp::GetBuildConfiguration())));
	}

	FText GetServiceDisplayName(const UCommonUserSubsystem* UserSubsystem)
	{
#if COMMONUSER_OSSV1
		if (UserSubsystem)
		{
			const FName ServiceName = UserSubsystem->GetOnlineSubsystemName();
			if (ServiceName == NAME_None)
			{
				return LOCTEXT("ServiceNone", "OFFLINE");
			}

			if (ServiceName == TEXT("NULL"))
			{
				return LOCTEXT("ServiceLocal", "LOCAL");
			}

			return FText::FromString(ServiceName.ToString().ToUpper());
		}
#endif

		return LOCTEXT("ServiceUnknown", "OFFLINE");
	}
}

UArenaStartupWidget::UArenaStartupWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputConfig = EArenaWidgetInputMode::Menu;
}

void UArenaStartupWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	SetIsFocusable(true);

	if (RetryLoginButton)
	{
		RetryLoginButton->OnClicked().AddUObject(this, &ThisClass::RequestRetryLogin);
	}

	if (ContinueOfflineButton)
	{
		ContinueOfflineButton->OnClicked().AddUObject(this, &ThisClass::RequestContinueOffline);
	}
}

void UArenaStartupWidget::NativeDestruct()
{
	UnbindUserSubsystem();

	Super::NativeDestruct();
}

void UArenaStartupWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	bHasTransitionedToMainMenu = false;
	bPendingLoginRequest = false;
	LastFailureDetail = FText::GetEmpty();

	BindUserSubsystem();
	SetState(EArenaStartupState::WaitingForInput, true);
}

void UArenaStartupWidget::NativeOnDeactivated()
{
	UnbindUserSubsystem();
	bPendingLoginRequest = false;

	Super::NativeOnDeactivated();
}

UWidget* UArenaStartupWidget::NativeGetDesiredFocusTarget() const
{
	if (UWidget* FocusTarget = BP_GetStartupFocusTarget(CurrentSnapshot.State))
	{
		return FocusTarget;
	}

	return const_cast<UArenaStartupWidget*>(this);
}

FReply UArenaStartupWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (CurrentSnapshot.State != EArenaStartupState::WaitingForInput)
	{
		return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
	}

	if (InKeyEvent.GetKey().IsModifierKey())
	{
		return FReply::Unhandled();
	}

	RequestStartGame();
	return FReply::Handled();
}

FReply UArenaStartupWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (CurrentSnapshot.State != EArenaStartupState::WaitingForInput)
	{
		return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
	}

	RequestStartGame();
	return FReply::Handled();
}

void UArenaStartupWidget::RequestStartGame()
{
	if (bPendingLoginRequest || bHasTransitionedToMainMenu || CurrentSnapshot.State == EArenaStartupState::LoggingIn)
	{
		return;
	}

	const UGameInstance* GameInstance = GetGameInstance();
	UCommonUserSubsystem* UserSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonUserSubsystem>() : nullptr;
	if (UserSubsystem && UserSubsystem->GetLocalPlayerInitializationState(0) == ECommonUserInitializationState::LoggedInOnline)
	{
		SetState(EArenaStartupState::OnlineReady, false);
		PushMainMenu();
		return;
	}

	StartOnlineLogin();
}

void UArenaStartupWidget::RequestRetryLogin()
{
	if (CurrentSnapshot.State != EArenaStartupState::LoginFailed || bPendingLoginRequest)
	{
		return;
	}

	StartOnlineLogin();
}

void UArenaStartupWidget::RequestContinueOffline()
{
	if (bPendingLoginRequest || bHasTransitionedToMainMenu)
	{
		return;
	}

	if (CurrentSnapshot.State != EArenaStartupState::LoginFailed && CurrentSnapshot.State != EArenaStartupState::WaitingForInput)
	{
		return;
	}

	const UGameInstance* GameInstance = GetGameInstance();
	if (UCommonUserSubsystem* UserSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonUserSubsystem>() : nullptr)
	{
		// The result is intentionally ignored: the player must never be locked out of Settings.
		FCommonUserInitializeParams Params;
		Params.LocalPlayerIndex = 0;
		Params.RequestedPrivilege = ECommonUserPrivilege::CanPlay;
		Params.OnlineContext = ECommonUserOnlineContext::Game;
		Params.bCanCreateNewLocalPlayer = false;
		Params.bCanUseGuestLogin = true;
		Params.bSuppressLoginErrors = true;
		UserSubsystem->TryToInitializeUser(Params);
	}

	SetState(EArenaStartupState::OfflineReady, false);
	PushMainMenu();
}

void UArenaStartupWidget::HandleUserInitializeComplete(const UCommonUserInfo* UserInfo, bool bSuccess, FText Error, ECommonUserPrivilege RequestedPrivilege, ECommonUserOnlineContext OnlineContext)
{
	if (!bPendingLoginRequest)
	{
		return;
	}

	if (UserInfo && UserInfo->LocalPlayerIndex != 0)
	{
		return;
	}

	bPendingLoginRequest = false;

	if (bSuccess)
	{
		SetState(RequestedPrivilege == ECommonUserPrivilege::CanPlay ? EArenaStartupState::OfflineReady : EArenaStartupState::OnlineReady, false);
		PushMainMenu();
		return;
	}

	LastFailureDetail = Error;
	SetState(EArenaStartupState::LoginFailed, false);
}

void UArenaStartupWidget::BindUserSubsystem()
{
	UnbindUserSubsystem();

	const UGameInstance* GameInstance = GetGameInstance();
	if (UCommonUserSubsystem* UserSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonUserSubsystem>() : nullptr)
	{
		UserSubsystem->OnUserInitializeComplete.AddDynamic(this, &ThisClass::HandleUserInitializeComplete);
		bBoundToUserSubsystem = true;
	}
}

void UArenaStartupWidget::UnbindUserSubsystem()
{
	if (!bBoundToUserSubsystem)
	{
		return;
	}

	bBoundToUserSubsystem = false;

	const UGameInstance* GameInstance = GetGameInstance();
	if (UCommonUserSubsystem* UserSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonUserSubsystem>() : nullptr)
	{
		UserSubsystem->OnUserInitializeComplete.RemoveDynamic(this, &ThisClass::HandleUserInitializeComplete);
	}
}

bool UArenaStartupWidget::StartOnlineLogin()
{
	const UGameInstance* GameInstance = GetGameInstance();
	UCommonUserSubsystem* UserSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonUserSubsystem>() : nullptr;
	if (!UserSubsystem)
	{
		LastFailureDetail = LOCTEXT("MissingUserSubsystem", "The user service is not available.");
		SetState(EArenaStartupState::LoginFailed, false);
		return false;
	}

	FCommonUserInitializeParams Params;
	Params.LocalPlayerIndex = 0;
	Params.RequestedPrivilege = ECommonUserPrivilege::CanPlayOnline;
	Params.OnlineContext = ECommonUserOnlineContext::Game;
	Params.bCanCreateNewLocalPlayer = false;
	Params.bCanUseGuestLogin = false;
	// Failures are presented inline with Retry and Continue Offline instead of a blocking dialog.
	Params.bSuppressLoginErrors = true;

	// The login can complete synchronously, so the pending state is established first.
	bPendingLoginRequest = true;
	LastFailureDetail = FText::GetEmpty();
	SetState(EArenaStartupState::LoggingIn, false);

	if (!UserSubsystem->TryToInitializeUser(Params))
	{
		bPendingLoginRequest = false;
		LastFailureDetail = LOCTEXT("LoginNotStarted", "The online login could not be started.");
		SetState(EArenaStartupState::LoginFailed, false);
		return false;
	}

	return true;
}

void UArenaStartupWidget::SetState(EArenaStartupState NewState, bool bIsInitialSnapshot)
{
	CurrentSnapshot = BuildSnapshot(NewState, LastFailureDetail);
	BP_OnStartupStateChanged(CurrentSnapshot, bIsInitialSnapshot);

	if (NewState == EArenaStartupState::LoginFailed)
	{
		// Move focus onto the failure actions so keyboard and gamepad users can act immediately.
		if (UWidget* FocusTarget = BP_GetStartupFocusTarget(NewState))
		{
			FocusTarget->SetFocus();
		}
	}
}

FArenaStartupStatusSnapshot UArenaStartupWidget::BuildSnapshot(EArenaStartupState State, const FText& FailureDetail) const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UCommonUserSubsystem* UserSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonUserSubsystem>() : nullptr;

	FArenaStartupStatusSnapshot Snapshot;
	Snapshot.State = State;
	Snapshot.OnlineServiceName = ArenaStartupWidget::GetServiceDisplayName(UserSubsystem);
	Snapshot.BuildInfoText = ArenaStartupWidget::GetBuildInfoText();

	if (UserSubsystem)
	{
		if (const UCommonUserInfo* UserInfo = UserSubsystem->GetUserInfoForLocalPlayerIndex(0))
		{
			const FString Nickname = UserInfo->GetNickname();
			if (!Nickname.IsEmpty())
			{
				Snapshot.PlayerDisplayName = FText::FromString(Nickname);
			}
		}
	}

	switch (State)
	{
		case EArenaStartupState::WaitingForInput:
			Snapshot.HeadlineText = LOCTEXT("WaitingHeadline", "PRESS ANY KEY TO START");
			Snapshot.DetailText = LOCTEXT("WaitingDetail", "Sign in to the online grid and enter the front-end terminal.");
			Snapshot.StatusBadgeText = LOCTEXT("WaitingBadge", "STANDBY");
			break;

		case EArenaStartupState::LoggingIn:
			Snapshot.HeadlineText = LOCTEXT("LoggingInHeadline", "INITIALIZING ONLINE PROFILE");
			Snapshot.DetailText = FText::Format(LOCTEXT("LoggingInDetail", "Connecting to {0}. This may take a few seconds."), Snapshot.OnlineServiceName);
			Snapshot.StatusBadgeText = LOCTEXT("LoggingInBadge", "AUTHENTICATING");
			Snapshot.bIsBusy = true;
			break;

		case EArenaStartupState::OnlineReady:
			Snapshot.HeadlineText = LOCTEXT("OnlineHeadline", "ONLINE PROFILE READY");
			Snapshot.DetailText = Snapshot.PlayerDisplayName.IsEmpty()
				? LOCTEXT("OnlineDetailAnonymous", "Entering the front-end terminal.")
				: FText::Format(LOCTEXT("OnlineDetail", "Welcome, {0}. Entering the front-end terminal."), Snapshot.PlayerDisplayName);
			Snapshot.StatusBadgeText = LOCTEXT("OnlineBadge", "ONLINE");
			Snapshot.bIsBusy = true;
			break;

		case EArenaStartupState::OfflineReady:
			Snapshot.HeadlineText = LOCTEXT("OfflineHeadline", "OFFLINE MODE");
			Snapshot.DetailText = LOCTEXT("OfflineDetail", "Online play is unavailable. Settings remain accessible.");
			Snapshot.StatusBadgeText = LOCTEXT("OfflineBadge", "OFFLINE");
			Snapshot.bIsBusy = true;
			break;

		case EArenaStartupState::LoginFailed:
		{
			const FText Guidance = LOCTEXT("LoginFailedGuidance", "Verify that Steam is running and online, retry the sign-in, or continue offline to access Settings.");
			Snapshot.HeadlineText = LOCTEXT("LoginFailedHeadline", "ONLINE LOGIN UNAVAILABLE");
			Snapshot.DetailText = FailureDetail.IsEmpty()
				? Guidance
				: FText::Format(LOCTEXT("LoginFailedDetail", "{0} {1}"), FailureDetail, Guidance);
			Snapshot.StatusBadgeText = LOCTEXT("LoginFailedBadge", "ERROR");
			Snapshot.bCanRetryLogin = true;
			Snapshot.bCanContinueOffline = true;
			break;
		}

		default:
			break;
	}

	return Snapshot;
}

void UArenaStartupWidget::PushMainMenu()
{
	if (bHasTransitionedToMainMenu)
	{
		return;
	}

	const TSubclassOf<UCommonActivatableWidget> MainMenuClass = MainMenuWidgetClass.LoadSynchronous();
	ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	if (!MainMenuClass || !LocalPlayer)
	{
		UE_LOG(LogArena, Error, TEXT("PushMainMenu failed on %s: MainMenuWidgetClass=%s, LocalPlayer=%s"),
			*GetNameSafe(this), *MainMenuWidgetClass.ToString(), *GetNameSafe(LocalPlayer));
		return;
	}

	bHasTransitionedToMainMenu = true;
	BP_OnTransitionToMainMenu();

	FGameplayTag LayerTag = MenuLayerTag;
	if (!LayerTag.IsValid())
	{
		LayerTag = TAG_UI_LAYER_MENU;
	}

	UCommonUIExtensions::PushContentToLayer_ForPlayer(LocalPlayer, LayerTag, MainMenuClass);
}

#undef LOCTEXT_NAMESPACE
