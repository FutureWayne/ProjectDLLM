// Copyright Epic Games, Inc. All Rights Reserved.
#include "CommonSessionMenuSubsystem.h"
#include "CommonSessionSubsystem.h"
#include "CommonUserSubsystem.h"
#include "CommonUIExtensions.h"
#include "CommonActivatableWidget.h"
#include "Blueprint/UserWidget.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Input/CommonUIActionRouterBase.h"
#include "Misc/ConfigCacheIni.h"
#include "NativeGameplayTags.h"
#include "UObject/SoftObjectPath.h"

bool UCommonSessionMenuSubsystem::Begin(UUserWidget* Menu, const TCHAR* ProgressClassConfigKey)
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
	SourceMenu = Menu;
	bRestoreEnabled = Menu->GetIsEnabled();
	// Subscribe before any request: OSS failures can complete synchronously.
	CreateHandle = Session->OnCreateSessionCompleteEvent.AddUObject(this, &ThisClass::Finish);
	JoinHandle = Session->OnJoinSessionCompleteEvent.AddUObject(this, &ThisClass::Finish);
	// CommonUI can activate the modal before it routes Back away from the source menu.
	InputToken = UCommonUIExtensions::SuspendInputForPlayer(GetLocalPlayer(), TEXT("SessionRequest"));
	Menu->SetIsEnabled(false);
	FString ProgressClassPath;
	GConfig->GetString(TEXT("/Script/CommonGame.CommonSessionMenuSubsystem"), ProgressClassConfigKey, ProgressClassPath, GGameIni);
	UClass* CancellableProgressClass = ProgressClassPath.IsEmpty()
		? nullptr
		: FSoftClassPath(ProgressClassPath).TryLoadClass<UCommonActivatableWidget>();
	UClass* ProgressClass = CancellableProgressClass ? CancellableProgressClass : ProgressWidgetClass.LoadSynchronous();
	if (ProgressClass)
	{
		ProgressWidget = UCommonUIExtensions::PushContentToLayer_ForPlayer(GetLocalPlayer(), FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Modal")), ProgressClass);
	}
	if (CancellableProgressClass && ProgressWidget.IsValid())
	{
		if (UCommonUIActionRouterBase* Router = GetLocalPlayer()->GetSubsystem<UCommonUIActionRouterBase>())
		{
			RoutingHandle = Router->OnBoundActionsUpdated().AddUObject(this, &ThisClass::HandleProgressRoutingChanged);
			HandleProgressRoutingChanged();
		}
	}
	return true;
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
	if (!Begin(Menu, bQuickPlay ? TEXT("QuickPlayProgressWidgetClass") : TEXT("HostProgressWidgetClass"))) { return; }
	if (bQuickPlay) { Sessions->QuickPlaySession(Menu->GetOwningPlayer(), Request); }
	else { Sessions->HostSession(Menu->GetOwningPlayer(), Request); }
}

void UCommonSessionMenuSubsystem::Join(UUserWidget* Menu, UCommonSession_SearchResult* Request)
{
	if (Begin(Menu, TEXT("JoinProgressWidgetClass"))) { Sessions->JoinSession(Menu->GetOwningPlayer(), Request); }
}

void UCommonSessionMenuSubsystem::Finish(const FOnlineResultInformation& Result)
{
	ReleaseProgress();
	if (!Result.bWasSuccessful && Result.ErrorId != TEXT("Cancelled"))
	{
		GetLocalPlayer()->GetGameInstance()->GetSubsystem<UCommonUserSubsystem>()->SendSystemMessage(FCommonUserTags::SystemMessage_Error,
			NSLOCTEXT("CommonGame", "SessionFailedTitle", "Session"), Result.ErrorText);
	}
}

void UCommonSessionMenuSubsystem::ReleaseProgress()
{
	if (Sessions.IsValid())
	{
		Sessions->OnCreateSessionCompleteEvent.Remove(CreateHandle);
		Sessions->OnJoinSessionCompleteEvent.Remove(JoinHandle);
	}
	Sessions.Reset();
	if (ProgressWidget.IsValid()) { UCommonUIExtensions::PopContentFromLayer(ProgressWidget.Get()); }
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
