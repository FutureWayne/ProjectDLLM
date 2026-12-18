// Copyright Ludens Studio. All Rights Reserved.


#include "UI/ArenaUIMessaging.h"

#include "Messaging/CommonGameDialog.h"
#include "NativeGameplayTags.h"
#include "CommonLocalPlayer.h"
#include "PrimaryGameLayout.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaUIMessaging)

class FSubsystemCollectionBase;

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UI_LAYER_MODAL, "UI.Layer.Modal");

void UArenaUIMessaging::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	
	ConfirmationDialogClassPtr = ConfirmationDialogClass.LoadSynchronous();
	ErrorDialogClassPtr = ErrorDialogClass.LoadSynchronous();
}

void UArenaUIMessaging::ShowConfirmation(UCommonGameDialogDescriptor* DialogDescriptor,
	FCommonMessagingResultDelegate ResultCallback)
{
	UCommonLocalPlayer* LocalPlayer = GetLocalPlayer<UCommonLocalPlayer>();
	UPrimaryGameLayout* RootLayout = LocalPlayer ? UPrimaryGameLayout::GetPrimaryGameLayout(LocalPlayer) : nullptr;
	if (RootLayout && ConfirmationDialogClassPtr && DialogDescriptor)
	{
		UCommonGameDialog* Dialog = RootLayout->PushWidgetToLayerStack<UCommonGameDialog>(TAG_UI_LAYER_MODAL, ConfirmationDialogClassPtr,
			[DialogDescriptor, ResultCallback](UCommonGameDialog& NewDialog)
			{
				NewDialog.SetupDialog(DialogDescriptor, ResultCallback);
			});
		if (Dialog)
		{
			return;
		}
	}

	// Match CommonGame's result for a confirmation that could not be created.
	ResultCallback.ExecuteIfBound(ECommonMessagingResult::Unknown);
}

void UArenaUIMessaging::ShowError(UCommonGameDialogDescriptor* DialogDescriptor,
	FCommonMessagingResultDelegate ResultCallback)
{
	if (UCommonLocalPlayer* LocalPlayer = GetLocalPlayer<UCommonLocalPlayer>())
	{
		if (UPrimaryGameLayout* RootLayout = LocalPlayer->GetRootUILayout())
		{
			RootLayout->PushWidgetToLayerStack<UCommonGameDialog>(TAG_UI_LAYER_MODAL, ErrorDialogClassPtr, [DialogDescriptor, ResultCallback](UCommonGameDialog& Dialog) {
				Dialog.SetupDialog(DialogDescriptor, ResultCallback);
			});
		}
	}
}
