// Copyright Ludens Studio. All Rights Reserved.


#include "UI/ArenaUIMessaging.h"

#include "Blueprint/UserWidget.h"
#include "Engine/World.h"
#include "GameState/ArenaGameState.h"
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

void UArenaUIMessaging::ExpireAtPlayPhase(UUserWidget* Message)
{
	if (!IsValid(Message) || !Message->IsInViewport())
	{
		return;
	}

	UWorld* World = Message->GetWorld();
	if (AArenaGameState* State = World ? World->GetGameState<AArenaGameState>() : nullptr)
	{
		State->WhenLocalPlayPhaseStarts(FSimpleDelegate::CreateWeakLambda(Message, [Message]()
		{
			if (Message->IsInViewport())
			{
				Message->RemoveFromParent();
			}
		}));
	}
	else if (World && !World->GetGameState())
	{
		// A remote ASC and its cue may arrive before the GameState actor channel.
		World->GameStateSetEvent.AddWeakLambda(Message, [Message](AGameStateBase* Game)
		{
			if (Game)
			{
				UArenaUIMessaging::ExpireAtPlayPhase(Message);
			}
		});
	}
}

void UArenaUIMessaging::ShowConfirmation(UCommonGameDialogDescriptor* DialogDescriptor,
	FCommonMessagingResultDelegate ResultCallback)
{
	ShowTrackedConfirmation(DialogDescriptor, ResultCallback);
}

UCommonGameDialog* UArenaUIMessaging::ShowTrackedConfirmation(UCommonGameDialogDescriptor* DialogDescriptor,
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
			return Dialog;
		}
	}

	// Match CommonGame's result for a confirmation that could not be created.
	ResultCallback.ExecuteIfBound(ECommonMessagingResult::Unknown);
	return nullptr;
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
