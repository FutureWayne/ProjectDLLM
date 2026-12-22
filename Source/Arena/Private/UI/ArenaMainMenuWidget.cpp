// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaMainMenuWidget.h"

#include "ArenaLogChannels.h"
#include "CommonSessionSubsystem.h"
#include "CommonUIExtensions.h"
#include "CommonUserSubsystem.h"
#include "Components/Image.h"
#include "Components/Widget.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Input/CommonUIInputTypes.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Materials/MaterialInterface.h"
#include "Messaging/CommonGameDialog.h"
#include "Messaging/CommonMessagingSubsystem.h"
#include "Misc/App.h"
#include "NativeGameplayTags.h"
#include "Settings/ArenaSettingsLocal.h"
#include "UI/ArenaMenuNavButton.h"

#define LOCTEXT_NAMESPACE "ArenaMainMenuWidget"

namespace ArenaMainMenuWidget
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UI_LAYER_MENU, "UI.Layer.Menu");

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

	FText MakeInitials(const FString& DisplayName)
	{
		FString Initials;
		for (const TCHAR Character : DisplayName)
		{
			if (FChar::IsAlnum(Character))
			{
				Initials.AppendChar(FChar::ToUpper(Character));
				if (Initials.Len() >= 2)
				{
					break;
				}
			}
		}

		return FText::FromString(Initials);
	}
}

UArenaMainMenuWidget::UArenaMainMenuWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputConfig = EArenaWidgetInputMode::Menu;
}

void UArenaMainMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

#if WITH_EDITOR
	// Uncooked Slate materials can still be compiling when the menu is first painted.
	const UImage* BackgroundImage = Cast<UImage>(GetWidgetFromName(TEXT("BackgroundImage")));
	if (BackgroundImage && FApp::CanEverRender())
	{
		if (UMaterialInterface* BackgroundMaterial = Cast<UMaterialInterface>(BackgroundImage->GetBrush().GetResourceObject()))
		{
			BackgroundMaterial->EnsureIsComplete();
		}
	}
#endif

	SetIsFocusable(true);

	if (QuickplayButton)
	{
		QuickplayButton->OnClicked().AddWeakLambda(this, [this]()
		{
			SetLastFocusedNavWidget(QuickplayButton);
			RequestQuickplay();
		});
	}

	if (HostGameButton)
	{
		HostGameButton->OnClicked().AddWeakLambda(this, [this]()
		{
			SetLastFocusedNavWidget(HostGameButton);
			RequestHostGame();
		});
	}

	if (BrowseServersButton)
	{
		BrowseServersButton->OnClicked().AddWeakLambda(this, [this]()
		{
			SetLastFocusedNavWidget(BrowseServersButton);
			RequestBrowseServers();
		});
	}

	if (SettingsButton)
	{
		SettingsButton->OnClicked().AddWeakLambda(this, [this]()
		{
			SetLastFocusedNavWidget(SettingsButton);
			RequestOpenSettings();
		});
	}

	if (CreditsButton)
	{
		CreditsButton->OnClicked().AddWeakLambda(this, [this]()
		{
			if (IsActivated() && BusyAction == EArenaMenuBusyAction::None)
			{
				SetLastFocusedNavWidget(CreditsButton);
				PushScreen(CreditsScreenClass);
			}
		});
	}

	if (QuitGameButton)
	{
		QuitGameButton->OnClicked().AddWeakLambda(this, [this]()
		{
			SetLastFocusedNavWidget(QuitGameButton);
			RequestQuitGame();
		});
	}

	if (!QuitBackAction.IsNull())
	{
		if (const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer())
		{
			if (LocalPlayer->ViewportClient)
			{
				RegisterUIActionBinding(FBindUIActionArgs(QuitBackAction, true, FSimpleDelegate::CreateUObject(this, &ThisClass::RequestQuitGame)));
			}
		}
	}
}

void UArenaMainMenuWidget::NativeDestruct()
{
	UnbindSubsystems();

	if (UArenaSettingsLocal* Settings = UArenaSettingsLocal::Get())
	{
		Settings->SetShouldUseFrontendPerformanceSettings(false);
	}
	Super::NativeDestruct();
}

void UArenaMainMenuWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	// Pushing a settings page deactivates the menu but keeps the frontend in memory.
	if (UArenaSettingsLocal* Settings = UArenaSettingsLocal::Get())
	{
		Settings->SetShouldUseFrontendPerformanceSettings(true);
	}

	BindSubsystems();

	bPendingLoginRequest = false;

	const UGameInstance* GameInstance = GetGameInstance();
	const UCommonSessionSubsystem* SessionSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonSessionSubsystem>() : nullptr;
	if (!SessionSubsystem || !SessionSubsystem->IsSessionBusy())
	{
		BusyAction = EArenaMenuBusyAction::None;
	}

	RefreshSnapshots(true);
	BP_OnBusyActionChanged(BusyAction);
}

void UArenaMainMenuWidget::NativeOnDeactivated()
{
	UnbindSubsystems();

	Super::NativeOnDeactivated();
}

UWidget* UArenaMainMenuWidget::NativeGetDesiredFocusTarget() const
{
	if (UWidget* FocusTarget = LastFocusedNavWidget.Get())
	{
		return FocusTarget;
	}

	if (UWidget* DefaultTarget = BP_GetDefaultFocusTarget())
	{
		return DefaultTarget;
	}

	return Super::NativeGetDesiredFocusTarget();
}

void UArenaMainMenuWidget::RequestQuickplay()
{
	BeginSessionAction(EArenaMenuBusyAction::Quickplay);
}

void UArenaMainMenuWidget::RequestHostGame()
{
	BeginSessionAction(EArenaMenuBusyAction::HostGame);
}

void UArenaMainMenuWidget::RequestBrowseServers()
{
	BeginSessionAction(EArenaMenuBusyAction::BrowseServers);
}

void UArenaMainMenuWidget::RequestOpenSettings()
{
	PushScreen(SettingsScreenClass);
}

void UArenaMainMenuWidget::RequestQuitGame()
{
	ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	UCommonMessagingSubsystem* Messaging = LocalPlayer ? LocalPlayer->GetSubsystem<UCommonMessagingSubsystem>() : nullptr;
	if (!Messaging)
	{
		UE_LOG(LogArena, Warning, TEXT("RequestQuitGame on %s found no messaging subsystem."), *GetNameSafe(this));
		return;
	}

	UCommonGameDialogDescriptor* Descriptor = UCommonGameDialogDescriptor::CreateConfirmationYesNo(
		LOCTEXT("QuitGameTitle", "QUIT GAME"),
		LOCTEXT("QuitGameBody", "Disconnect from the terminal and exit to desktop?"));

	Messaging->ShowConfirmation(Descriptor, FCommonMessagingResultDelegate::CreateWeakLambda(this, [this](ECommonMessagingResult Result)
	{
		if (Result == ECommonMessagingResult::Confirmed)
		{
			UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
		}
	}));
}

UCommonSession_HostSessionRequest* UArenaMainMenuWidget::CreateHostSessionRequest() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	UCommonSessionSubsystem* SessionSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonSessionSubsystem>() : nullptr;
	if (!SessionSubsystem)
	{
		return nullptr;
	}

	UCommonSession_HostSessionRequest* Request = SessionSubsystem->CreateOnlineHostSessionRequest();
	if (!Request)
	{
		return nullptr;
	}

	Request->OnlineMode = ECommonSessionOnlineMode::Online;
	Request->MapID = DefaultLobbyMapId;
	Request->MaxPlayerCount = DefaultMaxPlayerCount;
	Request->bUseLobbies = true;

	const UCommonUserSubsystem* UserSubsystem = GameInstance->GetSubsystem<UCommonUserSubsystem>();
	if (const UCommonUserInfo* UserInfo = UserSubsystem ? UserSubsystem->GetUserInfoForLocalPlayerIndex(0) : nullptr)
	{
		Request->ModeNameForAdvertisement = UserInfo->GetNickname();
	}

	return Request;
}

void UArenaMainMenuWidget::SetLastFocusedNavWidget(UWidget* InWidget)
{
	LastFocusedNavWidget = InWidget;
}

void UArenaMainMenuWidget::RefreshSnapshots(bool bIsInitialSnapshot)
{
	const EArenaMenuOnlineStatus OnlineStatus = GetOnlineStatus();

	ProfileSnapshot = BuildProfileSnapshot(OnlineStatus);
	PlaylistSnapshot = BuildPlaylistSnapshot();
	SystemSnapshot = BuildSystemSnapshot(OnlineStatus);

	BP_OnProfileSnapshotChanged(ProfileSnapshot, bIsInitialSnapshot);
	BP_OnPlaylistSnapshotChanged(PlaylistSnapshot, bIsInitialSnapshot);
	BP_OnSystemSnapshotChanged(SystemSnapshot, bIsInitialSnapshot);
}

void UArenaMainMenuWidget::HandleUserInitializeComplete(const UCommonUserInfo* UserInfo, bool bSuccess, FText Error, ECommonUserPrivilege RequestedPrivilege, ECommonUserOnlineContext OnlineContext)
{
	if (bPendingLoginRequest)
	{
		bPendingLoginRequest = false;

		if (bSuccess)
		{
			ExecutePendingAction();
		}
		else
		{
			// The failure dialog is raised by the game instance; the menu only returns to idle.
			SetBusyAction(EArenaMenuBusyAction::None);
		}
	}

	RefreshSnapshots(false);
}

void UArenaMainMenuWidget::HandleUserPrivilegeChanged(const UCommonUserInfo* UserInfo, ECommonUserPrivilege Privilege, ECommonUserAvailability OldAvailability, ECommonUserAvailability NewAvailability)
{
	RefreshSnapshots(false);
}

void UArenaMainMenuWidget::HandleSessionRequestComplete(const FOnlineResultInformation& Result)
{
	SetBusyAction(EArenaMenuBusyAction::None);
}

void UArenaMainMenuWidget::BindSubsystems()
{
	UnbindSubsystems();

	const UGameInstance* GameInstance = GetGameInstance();
	if (!GameInstance)
	{
		return;
	}

	if (UCommonUserSubsystem* UserSubsystem = GameInstance->GetSubsystem<UCommonUserSubsystem>())
	{
		UserSubsystem->OnUserInitializeComplete.AddDynamic(this, &ThisClass::HandleUserInitializeComplete);
		UserSubsystem->OnUserPrivilegeChanged.AddDynamic(this, &ThisClass::HandleUserPrivilegeChanged);
	}

	if (UCommonSessionSubsystem* SessionSubsystem = GameInstance->GetSubsystem<UCommonSessionSubsystem>())
	{
		CreateSessionCompleteHandle = SessionSubsystem->OnCreateSessionCompleteEvent.AddUObject(this, &ThisClass::HandleSessionRequestComplete);
		JoinSessionCompleteHandle = SessionSubsystem->OnJoinSessionCompleteEvent.AddUObject(this, &ThisClass::HandleSessionRequestComplete);
	}

	bBoundToSubsystems = true;
}

void UArenaMainMenuWidget::UnbindSubsystems()
{
	if (!bBoundToSubsystems)
	{
		return;
	}

	bBoundToSubsystems = false;

	const UGameInstance* GameInstance = GetGameInstance();
	if (!GameInstance)
	{
		return;
	}

	if (UCommonUserSubsystem* UserSubsystem = GameInstance->GetSubsystem<UCommonUserSubsystem>())
	{
		UserSubsystem->OnUserInitializeComplete.RemoveDynamic(this, &ThisClass::HandleUserInitializeComplete);
		UserSubsystem->OnUserPrivilegeChanged.RemoveDynamic(this, &ThisClass::HandleUserPrivilegeChanged);
	}

	if (UCommonSessionSubsystem* SessionSubsystem = GameInstance->GetSubsystem<UCommonSessionSubsystem>())
	{
		SessionSubsystem->OnCreateSessionCompleteEvent.Remove(CreateSessionCompleteHandle);
		SessionSubsystem->OnJoinSessionCompleteEvent.Remove(JoinSessionCompleteHandle);
	}

	CreateSessionCompleteHandle.Reset();
	JoinSessionCompleteHandle.Reset();
}

void UArenaMainMenuWidget::BeginSessionAction(EArenaMenuBusyAction Action)
{
	if (BusyAction != EArenaMenuBusyAction::None || Action == EArenaMenuBusyAction::None)
	{
		return;
	}

	SetBusyAction(Action);

	const UGameInstance* GameInstance = GetGameInstance();
	UCommonUserSubsystem* UserSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonUserSubsystem>() : nullptr;
	if (!UserSubsystem)
	{
		UE_LOG(LogArena, Warning, TEXT("BeginSessionAction on %s found no user subsystem."), *GetNameSafe(this));
		SetBusyAction(EArenaMenuBusyAction::None);
		return;
	}

	if (UserSubsystem->GetLocalPlayerInitializationState(0) == ECommonUserInitializationState::LoggedInOnline)
	{
		ExecutePendingAction();
		return;
	}

	FCommonUserInitializeParams Params;
	Params.LocalPlayerIndex = 0;
	Params.RequestedPrivilege = ECommonUserPrivilege::CanPlayOnline;
	Params.OnlineContext = ECommonUserOnlineContext::Game;
	Params.bCanCreateNewLocalPlayer = false;
	Params.bCanUseGuestLogin = false;
	Params.bSuppressLoginErrors = false;

	// The login can complete synchronously, so the pending flag is set before the request starts.
	bPendingLoginRequest = true;
	if (!UserSubsystem->TryToInitializeUser(Params))
	{
		bPendingLoginRequest = false;
		SetBusyAction(EArenaMenuBusyAction::None);
	}
}

void UArenaMainMenuWidget::ExecutePendingAction()
{
	switch (BusyAction)
	{
		case EArenaMenuBusyAction::Quickplay:
		case EArenaMenuBusyAction::HostGame:
		{
			UCommonSession_HostSessionRequest* Request = CreateHostSessionRequest();
			if (!Request)
			{
				UE_LOG(LogArena, Warning, TEXT("ExecutePendingAction on %s could not create a host session request."), *GetNameSafe(this));
				SetBusyAction(EArenaMenuBusyAction::None);
				return;
			}

			UCommonUIExtensions::HostSessionWithProgress(this, Request, BusyAction == EArenaMenuBusyAction::Quickplay);

			// The session menu subsystem disables this menu while it owns the request. A menu that is still
			// enabled means the request was rejected or has already finished without raising a completion event.
			if (BusyAction != EArenaMenuBusyAction::None && GetIsEnabled())
			{
				SetBusyAction(EArenaMenuBusyAction::None);
			}
			break;
		}

		case EArenaMenuBusyAction::BrowseServers:
			PushScreen(SessionBrowserScreenClass);
			SetBusyAction(EArenaMenuBusyAction::None);
			break;

		default:
			break;
	}
}

void UArenaMainMenuWidget::SetBusyAction(EArenaMenuBusyAction NewBusyAction)
{
	if (BusyAction == NewBusyAction)
	{
		return;
	}

	BusyAction = NewBusyAction;
	BP_OnBusyActionChanged(BusyAction);
	RefreshSnapshots(false);
}

EArenaMenuOnlineStatus UArenaMainMenuWidget::GetOnlineStatus() const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UCommonUserSubsystem* UserSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonUserSubsystem>() : nullptr;
	if (!UserSubsystem)
	{
		return EArenaMenuOnlineStatus::Offline;
	}

	switch (UserSubsystem->GetLocalPlayerInitializationState(0))
	{
		case ECommonUserInitializationState::LoggedInOnline:
			return EArenaMenuOnlineStatus::Online;

		case ECommonUserInitializationState::DoingInitialLogin:
		case ECommonUserInitializationState::DoingNetworkLogin:
			return EArenaMenuOnlineStatus::Initializing;

		case ECommonUserInitializationState::FailedtoLogin:
			return EArenaMenuOnlineStatus::Unavailable;

		default:
			return EArenaMenuOnlineStatus::Offline;
	}
}

void UArenaMainMenuWidget::PushScreen(const TSoftClassPtr<UCommonActivatableWidget>& ScreenClass)
{
	const TSubclassOf<UCommonActivatableWidget> LoadedClass = ScreenClass.LoadSynchronous();
	ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	if (!LoadedClass || !LocalPlayer)
	{
		UE_LOG(LogArena, Error, TEXT("PushScreen failed on %s: ScreenClass=%s, LocalPlayer=%s"),
			*GetNameSafe(this), *ScreenClass.ToString(), *GetNameSafe(LocalPlayer));
		return;
	}

	FGameplayTag LayerTag = MenuLayerTag;
	if (!LayerTag.IsValid())
	{
		LayerTag = ArenaMainMenuWidget::TAG_UI_LAYER_MENU;
	}

	UCommonUIExtensions::PushContentToLayer_ForPlayer(LocalPlayer, LayerTag, LoadedClass);
}

FArenaMainMenuProfileSnapshot UArenaMainMenuWidget::BuildProfileSnapshot(EArenaMenuOnlineStatus OnlineStatus) const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UCommonUserSubsystem* UserSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonUserSubsystem>() : nullptr;

	FString Nickname;
	if (const UCommonUserInfo* UserInfo = UserSubsystem ? UserSubsystem->GetUserInfoForLocalPlayerIndex(0) : nullptr)
	{
		Nickname = UserInfo->GetNickname();
	}

	const FText ServiceName = ArenaMainMenuWidget::GetServiceDisplayName(UserSubsystem);

	FArenaMainMenuProfileSnapshot Snapshot;
	Snapshot.OnlineStatus = OnlineStatus;
	Snapshot.DisplayName = Nickname.IsEmpty() ? LOCTEXT("UnknownOperator", "UNKNOWN OPERATOR") : FText::FromString(Nickname);
	Snapshot.Initials = Nickname.IsEmpty() ? LOCTEXT("UnknownInitials", "--") : ArenaMainMenuWidget::MakeInitials(Nickname);

	switch (OnlineStatus)
	{
		case EArenaMenuOnlineStatus::Online:
			Snapshot.StatusBadgeText = LOCTEXT("ProfileOnline", "ONLINE");
			Snapshot.ServiceDetailText = FText::Format(LOCTEXT("ProfileOnlineDetail", "{0} \u00B7 Online profile ready"), ServiceName);
			break;

		case EArenaMenuOnlineStatus::Initializing:
			Snapshot.StatusBadgeText = LOCTEXT("ProfileSyncing", "SYNCING");
			Snapshot.ServiceDetailText = FText::Format(LOCTEXT("ProfileSyncingDetail", "{0} \u00B7 Signing in"), ServiceName);
			break;

		case EArenaMenuOnlineStatus::Unavailable:
			Snapshot.StatusBadgeText = LOCTEXT("ProfileUnavailable", "UNAVAILABLE");
			Snapshot.ServiceDetailText = FText::Format(LOCTEXT("ProfileUnavailableDetail", "{0} \u00B7 Sign-in failed"), ServiceName);
			break;

		case EArenaMenuOnlineStatus::Offline:
		default:
			Snapshot.StatusBadgeText = LOCTEXT("ProfileOffline", "OFFLINE");
			Snapshot.ServiceDetailText = LOCTEXT("ProfileOfflineDetail", "Local profile \u00B7 Offline mode");
			break;
	}

	return Snapshot;
}

FArenaMainMenuPlaylistSnapshot UArenaMainMenuWidget::BuildPlaylistSnapshot() const
{
	FArenaMainMenuPlaylistSnapshot Snapshot;
	Snapshot.MaxPlayerCount = DefaultMaxPlayerCount;
	Snapshot.ModeTitle = LOCTEXT("PlaylistTitle", "TEAM DEATHMATCH");
	Snapshot.DescriptionText = LOCTEXT("PlaylistDescription", "Orange versus Cyan tactical arena combat. Coordinate gadgets and eliminate the opposing squad to win.");
	Snapshot.PlayerCapText = FText::Format(LOCTEXT("PlaylistPlayerCap", "MAX {0} PLAYERS"), FText::AsNumber(DefaultMaxPlayerCount));

	const int32 PlayersPerTeam = DefaultMaxPlayerCount / 2;
	Snapshot.FormatBadgeText = FText::Format(LOCTEXT("PlaylistFormat", "{0}V{0} TDM"), FText::AsNumber(PlayersPerTeam));

	return Snapshot;
}

FArenaMainMenuSystemSnapshot UArenaMainMenuWidget::BuildSystemSnapshot(EArenaMenuOnlineStatus OnlineStatus) const
{
	const UGameInstance* GameInstance = GetGameInstance();
	const UCommonUserSubsystem* UserSubsystem = GameInstance ? GameInstance->GetSubsystem<UCommonUserSubsystem>() : nullptr;
	const FText ServiceName = ArenaMainMenuWidget::GetServiceDisplayName(UserSubsystem);

	FArenaMainMenuSystemSnapshot Snapshot;
	Snapshot.OnlineStatus = OnlineStatus;
	Snapshot.BusyAction = BusyAction;
	Snapshot.BuildInfoText = FText::Format(LOCTEXT("BuildInfoFormat", "{0} ({1})"),
		FText::FromString(FApp::GetBuildVersion()),
		FText::FromString(LexToString(FApp::GetBuildConfiguration())));

	switch (BusyAction)
	{
		case EArenaMenuBusyAction::Quickplay:
			Snapshot.LinkBadgeText = LOCTEXT("LinkLinking", "LINKING");
			Snapshot.LinkStatusDetail = LOCTEXT("LinkQuickplay", "Searching for the best available match");
			return Snapshot;

		case EArenaMenuBusyAction::HostGame:
			Snapshot.LinkBadgeText = LOCTEXT("LinkLinking", "LINKING");
			Snapshot.LinkStatusDetail = LOCTEXT("LinkHost", "Creating your lobby");
			return Snapshot;

		case EArenaMenuBusyAction::BrowseServers:
			Snapshot.LinkBadgeText = LOCTEXT("LinkLinking", "LINKING");
			Snapshot.LinkStatusDetail = LOCTEXT("LinkBrowse", "Opening the session list");
			return Snapshot;

		default:
			break;
	}

	switch (OnlineStatus)
	{
		case EArenaMenuOnlineStatus::Online:
			Snapshot.LinkBadgeText = LOCTEXT("LinkReady", "READY");
			Snapshot.LinkStatusDetail = FText::Format(LOCTEXT("LinkReadyDetail", "Ready \u00B7 {0} online session available"), ServiceName);
			break;

		case EArenaMenuOnlineStatus::Initializing:
			Snapshot.LinkBadgeText = LOCTEXT("LinkLinking", "LINKING");
			Snapshot.LinkStatusDetail = FText::Format(LOCTEXT("LinkInitializingDetail", "Signing in to {0}"), ServiceName);
			break;

		case EArenaMenuOnlineStatus::Unavailable:
			Snapshot.LinkBadgeText = LOCTEXT("LinkUnavailable", "UNAVAILABLE");
			Snapshot.LinkStatusDetail = LOCTEXT("LinkUnavailableDetail", "Sign-in failed \u00B7 Online play is unavailable");
			break;

		case EArenaMenuOnlineStatus::Offline:
		default:
			Snapshot.LinkBadgeText = LOCTEXT("LinkOffline", "OFFLINE");
			Snapshot.LinkStatusDetail = LOCTEXT("LinkOfflineDetail", "Offline \u00B7 Sign in for online play");
			break;
	}

	return Snapshot;
}

#undef LOCTEXT_NAMESPACE
