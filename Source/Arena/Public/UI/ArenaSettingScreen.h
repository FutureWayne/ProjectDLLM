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

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;
	virtual UGameSettingRegistry* CreateRegistry() override;

	void HandleBackAction();
	void HandleResetAction();
	void HandleApplyAction();
	void HandleCancelChangesAction();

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
};
