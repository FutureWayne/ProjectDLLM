// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CommonUserTypes.h"
#include "Engine/DataTable.h"
#include "GameplayTagContainer.h"
#include "UI/ArenaActivatableWidget.h"
#include "UObject/PrimaryAssetId.h"
#include "ArenaMainMenuWidget.generated.h"

class UArenaMenuNavButton;
class UCommonSession_HostSessionRequest;
class UCommonUserInfo;
class UWidget;
struct FOnlineResultInformation;

UENUM(BlueprintType)
enum class EArenaMenuOnlineStatus : uint8
{
	Initializing,
	Online,
	Offline,
	Unavailable
};

UENUM(BlueprintType)
enum class EArenaMenuBusyAction : uint8
{
	None,
	Quickplay,
	HostGame,
	BrowseServers
};

/** Local operator identity shown on the main menu. */
USTRUCT(BlueprintType)
struct ARENA_API FArenaMainMenuProfileSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText DisplayName;

	/** Up to two uppercase characters derived from DisplayName. */
	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText Initials;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText StatusBadgeText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText ServiceDetailText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	EArenaMenuOnlineStatus OnlineStatus = EArenaMenuOnlineStatus::Initializing;
};

/** Playlist that Quickplay and Host Game create. Derived from the configured session defaults. */
USTRUCT(BlueprintType)
struct ARENA_API FArenaMainMenuPlaylistSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText ModeTitle;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText FormatBadgeText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText DescriptionText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText PlayerCapText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	int32 MaxPlayerCount = 0;
};

/** Online link and build state. Only values the runtime can actually read. */
USTRUCT(BlueprintType)
struct ARENA_API FArenaMainMenuSystemSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText LinkStatusDetail;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText LinkBadgeText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText BuildInfoText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	EArenaMenuOnlineStatus OnlineStatus = EArenaMenuOnlineStatus::Initializing;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	EArenaMenuBusyAction BusyAction = EArenaMenuBusyAction::None;
};

/**
 * Main menu controller. Owns login gating, session requests, navigation and quit confirmation, and raises
 * read-only snapshots. Layout, colors, materials, animation and sound live in the Widget Blueprint.
 */
UCLASS(Abstract, BlueprintType, Blueprintable)
class ARENA_API UArenaMainMenuWidget : public UArenaActivatableWidget
{
	GENERATED_BODY()

public:
	UArenaMainMenuWidget(const FObjectInitializer& ObjectInitializer);

	/** Joins the best available match, hosting one when none is found. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void RequestQuickplay();

	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void RequestHostGame();

	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void RequestBrowseServers();

	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void RequestOpenSettings();

	/** Asks for confirmation, then exits to the desktop. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void RequestQuitGame();

	/** Builds the host request used by Quickplay and Host Game from the configured defaults. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	UCommonSession_HostSessionRequest* CreateHostSessionRequest() const;

	/** Remembers the navigation widget that opened a sub screen so focus returns to it. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void SetLastFocusedNavWidget(UWidget* InWidget);

	/** Rebuilds and raises all snapshots. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void RefreshSnapshots(bool bIsInitialSnapshot);

	UFUNCTION(BlueprintPure, Category = "Arena|Menu")
	const FArenaMainMenuProfileSnapshot& GetProfileSnapshot() const
	{
		return ProfileSnapshot;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Menu")
	const FArenaMainMenuPlaylistSnapshot& GetPlaylistSnapshot() const
	{
		return PlaylistSnapshot;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Menu")
	const FArenaMainMenuSystemSnapshot& GetSystemSnapshot() const
	{
		return SystemSnapshot;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Menu")
	EArenaMenuBusyAction GetBusyAction() const
	{
		return BusyAction;
	}

protected:
	// UUserWidget interface
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	// End of UUserWidget interface

	// UCommonActivatableWidget interface
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	// End of UCommonActivatableWidget interface

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	void BP_OnProfileSnapshotChanged(const FArenaMainMenuProfileSnapshot& Snapshot, bool bIsInitialSnapshot);

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	void BP_OnPlaylistSnapshotChanged(const FArenaMainMenuPlaylistSnapshot& Snapshot, bool bIsInitialSnapshot);

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	void BP_OnSystemSnapshotChanged(const FArenaMainMenuSystemSnapshot& Snapshot, bool bIsInitialSnapshot);

	/** A session request started or finished. None means the menu is idle. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	void BP_OnBusyActionChanged(EArenaMenuBusyAction NewBusyAction);

	/** The navigation widget that should receive focus when no earlier choice is remembered. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	UWidget* BP_GetDefaultFocusTarget() const;

private:
	UFUNCTION()
	void HandleUserInitializeComplete(const UCommonUserInfo* UserInfo, bool bSuccess, FText Error, ECommonUserPrivilege RequestedPrivilege, ECommonUserOnlineContext OnlineContext);

	UFUNCTION()
	void HandleUserPrivilegeChanged(const UCommonUserInfo* UserInfo, ECommonUserPrivilege Privilege, ECommonUserAvailability OldAvailability, ECommonUserAvailability NewAvailability);

	void HandleSessionRequestComplete(const FOnlineResultInformation& Result);

	void BindSubsystems();
	void UnbindSubsystems();

	void BeginSessionAction(EArenaMenuBusyAction Action);
	void ExecutePendingAction();
	void SetBusyAction(EArenaMenuBusyAction NewBusyAction);

	EArenaMenuOnlineStatus GetOnlineStatus() const;
	void PushScreen(const TSoftClassPtr<UCommonActivatableWidget>& ScreenClass);

	FArenaMainMenuProfileSnapshot BuildProfileSnapshot(EArenaMenuOnlineStatus OnlineStatus) const;
	FArenaMainMenuPlaylistSnapshot BuildPlaylistSnapshot() const;
	FArenaMainMenuSystemSnapshot BuildSystemSnapshot(EArenaMenuOnlineStatus OnlineStatus) const;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Menu", meta = (AllowedTypes = "Map"))
	FPrimaryAssetId DefaultLobbyMapId;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Menu", meta = (ClampMin = "2"))
	int32 DefaultMaxPlayerCount = 6;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Menu")
	TSoftClassPtr<UCommonActivatableWidget> SessionBrowserScreenClass;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Menu")
	TSoftClassPtr<UCommonActivatableWidget> SettingsScreenClass;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Menu")
	TSoftClassPtr<UCommonActivatableWidget> CreditsScreenClass;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Menu", meta = (Categories = "UI.Layer"))
	FGameplayTag MenuLayerTag;

	/** Input action that opens the quit confirmation (Back / Escape). Optional. */
	UPROPERTY(EditDefaultsOnly, Category = "Arena|Menu", meta = (RowType = "/Script/CommonUI.CommonInputActionDataBase"))
	FDataTableRowHandle QuitBackAction;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
	TObjectPtr<UArenaMenuNavButton> QuickplayButton;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
	TObjectPtr<UArenaMenuNavButton> HostGameButton;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
	TObjectPtr<UArenaMenuNavButton> BrowseServersButton;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
	TObjectPtr<UArenaMenuNavButton> SettingsButton;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
	TObjectPtr<UArenaMenuNavButton> CreditsButton;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
	TObjectPtr<UArenaMenuNavButton> QuitGameButton;

	UPROPERTY(Transient)
	FArenaMainMenuProfileSnapshot ProfileSnapshot;

	UPROPERTY(Transient)
	FArenaMainMenuPlaylistSnapshot PlaylistSnapshot;

	UPROPERTY(Transient)
	FArenaMainMenuSystemSnapshot SystemSnapshot;

	TWeakObjectPtr<UWidget> LastFocusedNavWidget;

	EArenaMenuBusyAction BusyAction = EArenaMenuBusyAction::None;

	bool bPendingLoginRequest = false;

	bool bBoundToSubsystems = false;

	FDelegateHandle CreateSessionCompleteHandle;

	FDelegateHandle JoinSessionCompleteHandle;
};
