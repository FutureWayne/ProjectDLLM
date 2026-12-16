// Copyright Ludens Studio. All Rights Reserved.

#include "Messaging/CommonProgressDialog.h"

UCommonProgressDialog::UCommonProgressDialog()
{
	bIsBackHandler = true;
}

void UCommonProgressDialog::SetProgress(const FText& Title, const FText& Status)
{
	if (!bClosing)
	{
		const bool bInitial = !bHasProgress;
		bHasProgress = true;
		BP_OnProgressChanged(Title, Status, bInitial);
	}
}

bool UCommonProgressDialog::NativeOnHandleBackAction()
{
	RequestCancel();
	return true;
}

void UCommonProgressDialog::RequestCancel()
{
	if (IsActivated() && !bClosing)
	{
		OnCancelRequested.Broadcast();
	}
}

void UCommonProgressDialog::Dismiss()
{
	if (IsActivated() && !bClosing)
	{
		bClosing = true;
		BP_OnDismissRequested();
	}
}

void UCommonProgressDialog::BP_OnDismissRequested_Implementation()
{
	DeactivateWidget();
}

void UCommonProgressDialog::NativeOnDeactivated()
{
	OnCancelRequested.Clear();
	bHasProgress = false;
	bClosing = false;
	Super::NativeOnDeactivated();
}
