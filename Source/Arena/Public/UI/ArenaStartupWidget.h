// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CommonUserTypes.h"
#include "GameplayTagContainer.h"
#include "UI/ArenaActivatableWidget.h"
#include "ArenaStartupWidget.generated.h"

class IInputProcessor;
class UArenaChoiceDialogDescriptor;
class UArenaMenuNavButton;
class UCommonUserInfo;
class UWidget;
enum class ECommonMessagingResult : uint8;

UENUM(BlueprintType)
enum class EArenaStartupState : uint8
{
	WaitingForInput,
	LoggingIn,
	OnlineReady,
	OfflineReady,
	LoginFailed,
	ChoosingLanguage
};

/** Read-only snapshot the welcome screen presents. Contains business state and text only. */
USTRUCT(BlueprintType)
struct ARENA_API FArenaStartupStatusSnapshot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	EArenaStartupState State = EArenaStartupState::WaitingForInput;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText HeadlineText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText DetailText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText PlayerDisplayName;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText OnlineServiceName;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText StatusBadgeText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	FText BuildInfoText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	bool bCanRetryLogin = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	bool bCanContinueOffline = false;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu")
	bool bIsBusy = false;
};

/**
 * Welcome ("press any key") screen. Owns the login state machine and the transition to the main menu.
 * All presentation (layout, colors, materials, animation, sound) lives in the Widget Blueprint, which
 * consumes the snapshot raised through BP_OnStartupStateChanged.
 */
UCLASS(Abstract, BlueprintType, Blueprintable)
class ARENA_API UArenaStartupWidget : public UArenaActivatableWidget
{
	GENERATED_BODY()

public:
	UArenaStartupWidget(const FObjectInitializer& ObjectInitializer);

	/** Opens first-run language selection if needed, then proceeds to sign-in. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void RequestStartGame();

	/** Repeats the online login after a failure. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void RequestRetryLogin();

	/** Enters the main menu without an online profile so that Settings stays reachable. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void RequestContinueOffline();

	UFUNCTION(BlueprintPure, Category = "Arena|Menu")
	const FArenaStartupStatusSnapshot& GetStartupSnapshot() const
	{
		return CurrentSnapshot;
	}

protected:
	// UUserWidget interface
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	// End of UUserWidget interface

	// UCommonActivatableWidget interface
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	// End of UCommonActivatableWidget interface

	/** The startup snapshot changed. bIsInitialSnapshot is true for the snapshot raised on activation. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	void BP_OnStartupStateChanged(const FArenaStartupStatusSnapshot& Snapshot, bool bIsInitialSnapshot);

	/** The main menu is about to be pushed. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	void BP_OnTransitionToMainMenu();

	/** Returns the widget that should receive focus for the given state. Return nothing to focus this screen. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	UWidget* BP_GetStartupFocusTarget(EArenaStartupState State) const;

private:
	UFUNCTION()
	void HandleUserInitializeComplete(const UCommonUserInfo* UserInfo, bool bSuccess, FText Error, ECommonUserPrivilege RequestedPrivilege, ECommonUserOnlineContext OnlineContext);

	void HandleLanguageChoice(ECommonMessagingResult Result, TWeakObjectPtr<UArenaChoiceDialogDescriptor> Dialog);
	void ContinueToLogin();
	void BindUserSubsystem();
	void UnbindUserSubsystem();
	void RegisterAnyInputProcessor();
	void UnregisterAnyInputProcessor();

	bool CanAcceptAnyInput() const;
	bool HandlePreprocessedKeyDown(const FKeyEvent& InKeyEvent);
	bool HandlePreprocessedMouseButtonDown(const FPointerEvent& InMouseEvent);

	bool StartOnlineLogin();
	void SetState(EArenaStartupState NewState, bool bIsInitialSnapshot);
	FArenaStartupStatusSnapshot BuildSnapshot(EArenaStartupState State, const FText& FailureDetail) const;
	void PushMainMenu();

	friend class FArenaStartupAnyInputProcessor;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Menu")
	TSoftClassPtr<UCommonActivatableWidget> MainMenuWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Menu", meta = (Categories = "UI.Layer"))
	FGameplayTag MenuLayerTag;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
	TObjectPtr<UArenaMenuNavButton> RetryLoginButton;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Menu", meta = (BindWidgetOptional, AllowPrivateAccess = "true"))
	TObjectPtr<UArenaMenuNavButton> ContinueOfflineButton;

	UPROPERTY(Transient)
	FArenaStartupStatusSnapshot CurrentSnapshot;

	FText LastFailureDetail;

	bool bPendingLoginRequest = false;

	bool bHasTransitionedToMainMenu = false;

	bool bBoundToUserSubsystem = false;

	TSharedPtr<IInputProcessor> AnyInputProcessor;
};
