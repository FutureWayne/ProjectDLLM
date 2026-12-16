// Copyright Epic Games, Inc. All Rights Reserved.
#pragma once

#include "Subsystems/LocalPlayerSubsystem.h"
#include "CommonUserTypes.h"
#include "CommonSessionMenuSubsystem.generated.h"

class UUserWidget;
class UCommonActivatableWidget;
class UCommonSessionSubsystem;
class UCommonSession_HostSessionRequest;
class UCommonSession_SearchResult;
class UCommonProgressDialog;
enum class ECommonSessionProgress : uint8;

/** Owns menu progress independently of widgets that can be destroyed during travel. */
UCLASS(Config=Game)
class COMMONGAME_API UCommonSessionMenuSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()
public:
	void Host(UUserWidget* Menu, UCommonSession_HostSessionRequest* Request, bool bQuickPlay);
	void Join(UUserWidget* Menu, UCommonSession_SearchResult* Request);
	virtual void Deinitialize() override;
private:
	enum class ERequest : uint8 { Host, QuickPlay, Join };

	bool Begin(UUserWidget* Menu, ERequest Request);
	void HandleSessionProgress(ECommonSessionProgress Progress);

	UFUNCTION()
	void CancelRequest();

	void HandleProgressRoutingChanged();
	void ReleaseInputGuard();
	void Finish(const FOnlineResultInformation& Result);
	void ReleaseProgress(bool bDismiss = false);

	UPROPERTY(Config)
	TSoftClassPtr<UCommonProgressDialog> SessionProgressWidgetClass;

	UPROPERTY(Config)
	TSoftClassPtr<UCommonActivatableWidget> ProgressWidgetClass;

	TWeakObjectPtr<UCommonSessionSubsystem> Sessions;
	TWeakObjectPtr<UUserWidget> SourceMenu;
	TWeakObjectPtr<UCommonActivatableWidget> ProgressWidget;
	FName InputToken;
	FDelegateHandle RoutingHandle;
	bool bRestoreEnabled = true;
	ERequest ActiveRequest = ERequest::Host;
	FDelegateHandle CreateHandle;
	FDelegateHandle JoinHandle;
	FDelegateHandle ProgressHandle;
};
