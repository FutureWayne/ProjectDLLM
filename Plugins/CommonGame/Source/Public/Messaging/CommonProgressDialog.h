// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CommonActivatableWidget.h"
#include "CommonProgressDialog.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FCommonProgressCancelRequested);

/** Cancellable, indeterminate progress. The caller owns the operation and decides when it ends. */
UCLASS(Abstract, Blueprintable)
class COMMONGAME_API UCommonProgressDialog : public UCommonActivatableWidget
{
	GENERATED_BODY()

public:
	UCommonProgressDialog();

	UFUNCTION(BlueprintCallable, Category = "Progress")
	void SetProgress(const FText& Title, const FText& Status);

	UFUNCTION(BlueprintCallable, Category = "Progress")
	void Dismiss();

	UPROPERTY(BlueprintAssignable, Category = "Progress")
	FCommonProgressCancelRequested OnCancelRequested;

protected:
	virtual void NativeOnDeactivated() override;
	virtual bool NativeOnHandleBackAction() override;

	UFUNCTION(BlueprintCallable, Category = "Progress")
	void RequestCancel();

	UFUNCTION(BlueprintImplementableEvent, Category = "Progress")
	void BP_OnProgressChanged(const FText& Title, const FText& Status, bool bInitial);

	/** Overrides must call DeactivateWidget when dismissal is complete. */
	UFUNCTION(BlueprintNativeEvent, Category = "Progress")
	void BP_OnDismissRequested();

private:
	bool bHasProgress = false;
	bool bClosing = false;
};
