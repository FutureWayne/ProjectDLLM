// Copyright Epic Games, Inc. All Rights Reserved.
#include "CommonSessionMenuSubsystem.h"
#include "CommonGameInstance.h"
#include "CommonSessionSubsystem.h"
#include "CommonUserSubsystem.h"
#include "CommonUIExtensions.h"
#include "CommonActivatableWidget.h"
#include "Blueprint/UserWidget.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Messaging/CommonProgressDialog.h"
#include "NativeGameplayTags.h"

#define LOCTEXT_NAMESPACE "CommonSessionMenu"

bool UCommonSessionMenuSubsystem::Begin(UUserWidget* Menu, ERequest Request)
{
	UCommonSessionSubsystem* Session = GetLocalPlayer()->GetGameInstance()->GetSubsystem<UCommonSessionSubsystem>();
	if (!Menu || Menu->GetOwningLocalPlayer() != GetLocalPlayer() || !Session) { return false; }
	if (Sessions.IsValid() || Session->IsSessionBusy())
	{
		GetLocalPlayer()->GetGameInstance()->GetSubsystem<UCommonUserSubsystem>()->SendSystemMessage(FCommonUserTags::SystemMessage_Error,
			NSLOCTEXT("CommonGame", "SessionBusyTitle", "Session"), NSLOCTEXT("CommonGame", "SessionBusy", "Another session request is still in progress. Please wait."));
		return false;
	}
	Sessions = Session;
	ActiveRequest = Request;
	SourceMenu = Menu;
	bRestoreEnabled = Menu->GetIsEnabled();
	// Subscribe before any request: OSS failures can complete synchronously.
	CreateHandle = Session->OnCreateSessionCompleteEvent.AddUObject(this, &ThisClass::Finish);
	JoinHandle = Session->OnJoinSessionCompleteEvent.AddUObject(this, &ThisClass::Finish);
	// CommonUI can activate the modal before it routes Back away from the source menu.
	InputToken = UCommonUIExtensions::SuspendInputForPlayer(GetLocalPlayer(), TEXT("SessionRequest"));
	Menu->SetIsEnabled(false);
	UClass* ProgressClass = SessionProgressWidgetClass.LoadSynchronous();
	if (!ProgressClass)
	{
		ProgressClass = ProgressWidgetClass.LoadSynchronous();
	}
	if (ProgressClass)
	{
		ProgressWidget = UCommonUIExtensions::PushContentToLayer_ForPlayer(GetLocalPlayer(), FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Modal")), ProgressClass);
	}
	if (UCommonProgressDialog* Dialog = Cast<UCommonProgressDialog>(ProgressWidget.Get()))
	{
		Dialog->OnCancelRequested.AddDynamic(this, &ThisClass::CancelRequest);
		ProgressHandle = Session->OnSessionProgress.AddUObject(this, &ThisClass::HandleSessionProgress);
		if (UCommonUIActionRouterBase* Router = GetLocalPlayer()->GetSubsystem<UCommonUIActionRouterBase>())
		{
			RoutingHandle = Router->OnBoundActionsUpdated().AddUObject(this, &ThisClass::HandleProgressRoutingChanged);
			HandleProgressRoutingChanged();
		}
	}
	return true;
}

void UCommonSessionMenuSubsystem::HandleSessionProgress(ECommonSessionProgress Progress)
{
	UCommonProgressDialog* Dialog = Cast<UCommonProgressDialog>(ProgressWidget.Get());
	if (!Dialog)
	{
		return;
	}

	// Keep the initiating action as the title through Quick Play's host or join handoff.
	FText Title;
	switch (ActiveRequest)
	{
	case ERequest::Host:
		Title = LOCTEXT("HostGame", "HOST GAME");
		break;
	case ERequest::QuickPlay:
		Title = LOCTEXT("QuickJoin", "QUICK JOIN");
		break;
	case ERequest::Join:
		Title = LOCTEXT("JoinSession", "JOIN SESSION");
		break;
	}

	FText Status;
	switch (Progress)
	{
	case ECommonSessionProgress::Searching:
		Status = LOCTEXT("Searching", "Searching for an open room");
		break;
	case ECommonSessionProgress::Creating:
		Status = ActiveRequest == ERequest::QuickPlay
			? LOCTEXT("AutoHosting", "No open rooms found. Creating a room.")
			: LOCTEXT("Creating", "Creating a public room");
		break;
	case ECommonSessionProgress::Joining:
		Status = ActiveRequest == ERequest::Join
			? LOCTEXT("JoiningSelected", "Joining the selected room")
			: LOCTEXT("Joining", "Joining a room");
		break;
	case ECommonSessionProgress::StartingLobby:
		Status = ActiveRequest == ERequest::QuickPlay
			? LOCTEXT("AutoStartingLobby", "No open rooms found. Starting a new lobby.")
			: LOCTEXT("StartingLobby", "Starting the lobby");
		break;
	case ECommonSessionProgress::Connecting:
		Status = LOCTEXT("Connecting", "Connecting to the server");
		break;
	}
	Dialog->SetProgress(Title, Status);
}

void UCommonSessionMenuSubsystem::CancelRequest()
{
	if (Sessions.IsValid() && Sessions->IsSessionBusy())
	{
		Sessions->CleanUpSessions();
	}
}

void UCommonSessionMenuSubsystem::HandleProgressRoutingChanged()
{
	const UCommonUIActionRouterBase* Router = GetLocalPlayer()->GetSubsystem<UCommonUIActionRouterBase>();
	if (Router && ProgressWidget.IsValid() && Router->GetLeafmostActivatableWidget() == ProgressWidget.Get())
	{
		ReleaseInputGuard();
	}
}

void UCommonSessionMenuSubsystem::ReleaseInputGuard()
{
	if (RoutingHandle.IsValid())
	{
		if (UCommonUIActionRouterBase* Router = GetLocalPlayer()->GetSubsystem<UCommonUIActionRouterBase>())
		{
			Router->OnBoundActionsUpdated().Remove(RoutingHandle);
		}
		RoutingHandle.Reset();
	}
	UCommonUIExtensions::ResumeInputForPlayer(GetLocalPlayer(), InputToken);
	InputToken = NAME_None;
}

void UCommonSessionMenuSubsystem::Host(UUserWidget* Menu, UCommonSession_HostSessionRequest* Request, bool bQuickPlay)
{
	if (!Begin(Menu, bQuickPlay ? ERequest::QuickPlay : ERequest::Host)) { return; }
	if (bQuickPlay) { Sessions->QuickPlaySession(Menu->GetOwningPlayer(), Request); }
	else { Sessions->HostSession(Menu->GetOwningPlayer(), Request); }
}

void UCommonSessionMenuSubsystem::Join(UUserWidget* Menu, UCommonSession_SearchResult* Request)
{
	if (Begin(Menu, ERequest::Join)) { Sessions->JoinSession(Menu->GetOwningPlayer(), Request); }
}

void UCommonSessionMenuSubsystem::Finish(const FOnlineResultInformation& Result)
{
	const bool bCancelled = Result.ErrorId == TEXT("Cancelled");
	const bool bHandledByRecovery = Sessions.IsValid()
		&& Sessions->IsConnectionRecoveryPending()
		&& Cast<UCommonGameInstance>(GetLocalPlayer()->GetGameInstance()) != nullptr;
	ReleaseProgress(bCancelled);
	if (!Result.bWasSuccessful && !bCancelled && !bHandledByRecovery)
	{
		FText Title = NSLOCTEXT("CommonGame", "SessionFailedTitle", "Session");
		if (Result.ErrorId == TEXT("LobbyFull") || Result.ErrorId == TEXT("SessionIsFull"))
		{
			Title = NSLOCTEXT("CommonGame", "LobbyFullTitle", "Lobby Full");
		}
		else if (Result.ErrorId == TEXT("LobbyClosed"))
		{
			Title = NSLOCTEXT("CommonGame", "LobbyClosedTitle", "Lobby Closed");
		}
		GetLocalPlayer()->GetGameInstance()->GetSubsystem<UCommonUserSubsystem>()->SendSystemMessage(FCommonUserTags::SystemMessage_Error,
			Title, Result.ErrorText);
	}
}

void UCommonSessionMenuSubsystem::ReleaseProgress(bool bDismiss)
{
	if (Sessions.IsValid())
	{
		Sessions->OnCreateSessionCompleteEvent.Remove(CreateHandle);
		Sessions->OnJoinSessionCompleteEvent.Remove(JoinHandle);
		Sessions->OnSessionProgress.Remove(ProgressHandle);
	}
	Sessions.Reset();
	UCommonProgressDialog* Dialog = Cast<UCommonProgressDialog>(ProgressWidget.Get());
	if (Dialog)
	{
		Dialog->OnCancelRequested.RemoveDynamic(this, &ThisClass::CancelRequest);
	}
	// Requests can finish before CommonUI has even routed input to the dialog.
	if (bDismiss && Dialog && Dialog->IsActivated() && !RoutingHandle.IsValid())
	{
		Dialog->Dismiss();
	}
	else if (ProgressWidget.IsValid())
	{
		UCommonUIExtensions::PopContentFromLayer(ProgressWidget.Get());
	}
	ProgressWidget.Reset();
	ReleaseInputGuard();
	if (SourceMenu.IsValid()) { SourceMenu->SetIsEnabled(bRestoreEnabled); }
	SourceMenu.Reset();
}

void UCommonSessionMenuSubsystem::Deinitialize()
{
	ReleaseProgress();
	Super::Deinitialize();
}

#undef LOCTEXT_NAMESPACE
