// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Widgets/GameSettingScreen.h"
#include "ArenaSettingScreen.generated.h"

class UGameSettingRegistry;
class UArenaTabListWidgetBase;
class UObject;

/**
 * 
 */
UCLASS(Abstract, meta = (Category = "Settings", DisableNativeTick))
class ARENA_API UArenaSettingScreen : public UGameSettingScreen
{
	GENERATED_BODY()

public:
	/** Returns true while a top-level close request is in progress. */
	UFUNCTION(BlueprintPure, Category = "Settings")
	bool IsClosing() const { return bIsClosing; }

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual void NativeDestruct() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual UGameSettingRegistry* CreateRegistry() override;

	void HandleBackAction();
	void HandleApplyAction();
	void HandleCancelChangesAction();

	/**
	 * Raised when a top-level back action is accepted after subpage navigation is exhausted and changes are applied.
	 * Return true if the Blueprint handles completing the close via CompleteCloseRequest(); return false to deactivate immediately.
	 */
	UFUNCTION(BlueprintNativeEvent, Category = "Settings")
	bool BP_OnCloseRequested();
	virtual bool BP_OnCloseRequested_Implementation();

	/** Deactivates the screen once to finish a pending Blueprint-handled close request. */
	UFUNCTION(BlueprintCallable, Category = "Settings")
	void CompleteCloseRequest();

	virtual void OnSettingsDirtyStateChanged_Implementation(bool bSettingsDirty) override;

private:
	void ResetClosingState();

protected:
	UPROPERTY(BlueprintReadOnly, Category = Input, meta = (BindWidget, OptionalWidget = true, AllowPrivateAccess = true))
	TObjectPtr<UArenaTabListWidgetBase> TopSettingsTabs;
	
	UPROPERTY(EditDefaultsOnly)
	FDataTableRowHandle BackInputActionData;

	UPROPERTY(EditDefaultsOnly)
	FDataTableRowHandle ApplyInputActionData;

	UPROPERTY(EditDefaultsOnly)
	FDataTableRowHandle CancelChangesInputActionData;

	FUIActionBindingHandle BackHandle;
	FUIActionBindingHandle ApplyHandle;
	FUIActionBindingHandle CancelChangesHandle;

private:
	bool bIsClosing = false;
	bool bPausedTabListInput = false;
};
