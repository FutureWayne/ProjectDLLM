// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Widgets/GameSettingScreen.h"
#include "ArenaSettingScreen.generated.h"

class UGameSettingRegistry;
class UArenaTabListWidgetBase;
class UObject;

/** Routes CommonUI actions to the local player's settings transaction. */
UCLASS(Abstract, meta = (Category = "Settings", DisableNativeTick))
class ARENA_API UArenaSettingScreen : public UGameSettingScreen
{
	GENERATED_BODY()

public:
	/** True after a top-level back action has been accepted and before deactivation. */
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
	void HandleResetAction();
	void HandleApplyAction();
	void HandleCancelChangesAction();

	/** Return true to finish an accepted close later by calling CompleteCloseRequest. */
	UFUNCTION(BlueprintNativeEvent, Category = "Settings")
	bool BP_OnCloseRequested();
	virtual bool BP_OnCloseRequested_Implementation();

	/** Completes a pending Blueprint-handled close once. */
	UFUNCTION(BlueprintCallable, Category = "Settings")
	void CompleteCloseRequest();

	virtual void OnSettingsDirtyStateChanged_Implementation(bool bSettingsDirty) override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Settings")
	void OnPendingChangesChanged(bool bHasChanges);

protected:
	UPROPERTY(BlueprintReadOnly, Category = Input, meta = (BindWidget, OptionalWidget = true, AllowPrivateAccess = true))
	TObjectPtr<UArenaTabListWidgetBase> TopSettingsTabs;
	
	UPROPERTY(EditDefaultsOnly)
	FDataTableRowHandle BackInputActionData;

	UPROPERTY(EditDefaultsOnly)
	FDataTableRowHandle ApplyInputActionData;

	UPROPERTY(EditDefaultsOnly)
	FDataTableRowHandle CancelChangesInputActionData;

	UPROPERTY(EditDefaultsOnly, Category = "Input")
	FDataTableRowHandle ResetInputActionData;

	FUIActionBindingHandle BackHandle;
	FUIActionBindingHandle ResetHandle;
	FUIActionBindingHandle ApplyHandle;
	FUIActionBindingHandle CancelChangesHandle;

private:
	bool CanHandleSettingsAction() const;
	void BeginCloseRequest();
	void ResetClosingState();

	bool bAwaitingDiscardDecision = false;
	bool bIsClosing = false;
	bool bPausedTabListInput = false;
};
