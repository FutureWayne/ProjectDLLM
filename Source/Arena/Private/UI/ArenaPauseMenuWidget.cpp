// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaPauseMenuWidget.h"

#include "ArenaLogChannels.h"
#include "CommonSessionSubsystem.h"
#include "CommonUIExtensions.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Messaging/CommonGameDialog.h"
#include "Messaging/CommonMessagingSubsystem.h"
#include "NativeGameplayTags.h"
#include "UI/ArenaMenuNavButton.h"

#define LOCTEXT_NAMESPACE "ArenaPauseMenuWidget"

namespace ArenaPauseMenuWidget
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UI_LAYER_MENU, "UI.Layer.Menu");
}

UArenaPauseMenuWidget::UArenaPauseMenuWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputConfig = EArenaWidgetInputMode::Menu;
	bIsBackHandler = true;
	bIsBackActionDisplayedInActionBar = false;
	bSupportsActivationFocus = true;
}

void UArenaPauseMenuWidget::NativePreConstruct()
{
	Super::NativePreConstruct();

	ApplyButtonMetadata();
}

void UArenaPauseMenuWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	SetIsFocusable(true);
	ApplyButtonMetadata();

	// CommonUI's default back action router requires a valid ViewportClient to resolve UserIndex.
	// Keep bIsBackHandler active for all live game/PIE sessions, and skip auto-binding only in headless tests.
	const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	if (!LocalPlayer || !LocalPlayer->ViewportClient)
	{
		bIsBackHandler = false;
	}

	if (ResumeButton)
	{
		ResumeButton->OnClicked().AddWeakLambda(this, [this]()
		{
			RequestResume();
		});
	}

	if (SettingsButton)
	{
		SettingsButton->OnClicked().AddWeakLambda(this, [this]()
		{
			LastFocusedNavWidget = SettingsButton;
			RequestOpenSettings();
		});
	}

	if (LeaveMatchButton)
	{
		LeaveMatchButton->OnClicked().AddWeakLambda(this, [this]()
		{
			LastFocusedNavWidget = LeaveMatchButton;
			RequestLeaveMatch();
		});
	}

	if (QuitGameButton)
	{
		QuitGameButton->OnClicked().AddWeakLambda(this, [this]()
		{
			LastFocusedNavWidget = QuitGameButton;
			RequestQuitGame();
		});
	}
}

void UArenaPauseMenuWidget::NativeOnActivated()
{
	Super::NativeOnActivated();

	if (!LastFocusedNavWidget.IsValid())
	{
		LastFocusedNavWidget = ResumeButton;
	}
}

void UArenaPauseMenuWidget::NativeDestruct()
{
	LastFocusedNavWidget.Reset();

	Super::NativeDestruct();
}

bool UArenaPauseMenuWidget::NativeOnHandleBackAction()
{
	LastFocusedNavWidget.Reset();

	return Super::NativeOnHandleBackAction();
}

UWidget* UArenaPauseMenuWidget::NativeGetDesiredFocusTarget() const
{
	if (UWidget* FocusTarget = LastFocusedNavWidget.Get())
	{
		return FocusTarget;
	}

	if (ResumeButton)
	{
		return ResumeButton;
	}

	return Super::NativeGetDesiredFocusTarget();
}

void UArenaPauseMenuWidget::RequestResume()
{
	LastFocusedNavWidget.Reset();
	DeactivateWidget();
}

void UArenaPauseMenuWidget::RequestOpenSettings()
{
	if (SettingsScreenClass.IsNull())
	{
		UE_LOG(LogArena, Warning, TEXT("RequestOpenSettings on %s has unset SettingsScreenClass."), *GetNameSafe(this));
		return;
	}

	ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	if (!LocalPlayer)
	{
		return;
	}

	if (UClass* LoadedSettingsClass = SettingsScreenClass.Get())
	{
		UCommonUIExtensions::PushContentToLayer_ForPlayer(LocalPlayer, ArenaPauseMenuWidget::TAG_UI_LAYER_MENU, LoadedSettingsClass);
		return;
	}

	UCommonUIExtensions::PushStreamedContentToLayer_ForPlayer(LocalPlayer, ArenaPauseMenuWidget::TAG_UI_LAYER_MENU, SettingsScreenClass);
}

void UArenaPauseMenuWidget::RequestLeaveMatch()
{
	ULocalPlayer* LocalPlayer = GetOwningLocalPlayer();
	UCommonMessagingSubsystem* Messaging = LocalPlayer ? LocalPlayer->GetSubsystem<UCommonMessagingSubsystem>() : nullptr;
	if (!Messaging)
	{
		UE_LOG(LogArena, Warning, TEXT("RequestLeaveMatch on %s found no messaging subsystem."), *GetNameSafe(this));
		return;
	}

	UCommonGameDialogDescriptor* Descriptor = UCommonGameDialogDescriptor::CreateConfirmationYesNo(
		LOCTEXT("LeaveMatchTitle", "LEAVE MATCH"),
		LOCTEXT("LeaveMatchBody", "Disconnect from the current match and return to the main menu?"));

	Messaging->ShowConfirmation(Descriptor, FCommonMessagingResultDelegate::CreateWeakLambda(this, [this](ECommonMessagingResult Result)
	{
		if (Result == ECommonMessagingResult::Confirmed)
		{
			CleanUpActiveSessions();
			if (!FrontEndMapReference.IsNull())
			{
				UGameplayStatics::OpenLevelBySoftObjectPtr(this, FrontEndMapReference, true);
			}
			else
			{
				UE_LOG(LogArena, Warning, TEXT("RequestLeaveMatch on %s has unset FrontEndMapReference."), *GetNameSafe(this));
			}
		}
	}));
}

void UArenaPauseMenuWidget::RequestQuitGame()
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
			CleanUpActiveSessions();
			UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
		}
	}));
}

void UArenaPauseMenuWidget::ApplyButtonMetadata()
{
	if (ResumeButton)
	{
		ResumeButton->SetNavMetadata(FText::GetEmpty(), LOCTEXT("ResumeLabel", "RESUME"), FText::GetEmpty(), false);
	}

	if (SettingsButton)
	{
		SettingsButton->SetNavMetadata(FText::GetEmpty(), LOCTEXT("SettingsLabel", "SETTINGS"), FText::GetEmpty(), false);
	}

	if (LeaveMatchButton)
	{
		LeaveMatchButton->SetNavMetadata(FText::GetEmpty(), LOCTEXT("LeaveMatchLabel", "LEAVE MATCH"), FText::GetEmpty(), false);
	}

	if (QuitGameButton)
	{
		QuitGameButton->SetNavMetadata(FText::GetEmpty(), LOCTEXT("QuitGameLabel", "QUIT GAME"), FText::GetEmpty(), true);
	}
}

void UArenaPauseMenuWidget::CleanUpActiveSessions() const
{
	if (const UGameInstance* GameInstance = GetGameInstance())
	{
		if (UCommonSessionSubsystem* SessionSubsystem = GameInstance->GetSubsystem<UCommonSessionSubsystem>())
		{
			SessionSubsystem->CleanUpSessions();
		}
	}
}

#undef LOCTEXT_NAMESPACE
