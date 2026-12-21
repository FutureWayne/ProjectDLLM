// Copyright Ludens Studio. All Rights Reserved.


#include "UI/ArenaConfirmationScreen.h"

#if WITH_EDITOR
#include "CommonInputSettings.h"
#include "Editor/WidgetCompilerLog.h"
#endif

#include "CommonBorder.h"
#include "CommonButtonBase.h"
#include "CommonRichTextBlock.h"
#include "CommonRotator.h"
#include "CommonTextBlock.h"
#include "Components/DynamicEntryBox.h"
#include "ICommonInputModule.h"
#include "Input/Events.h"
#include "InputCoreTypes.h"
#include "UI/ArenaButtonBase.h"
#include "UI/ArenaMenuNavButton.h"

void UArenaConfirmationScreen::SetupDialog(UCommonGameDialogDescriptor* Descriptor,
	FCommonMessagingResultDelegate ResultCallback)
{
	Super::SetupDialog(Descriptor, ResultCallback);

	Text_Title->SetText(Descriptor->Header);
	RichText_Description->SetText(Descriptor->Body);

	ChoiceDescriptor = Cast<UArenaChoiceDialogDescriptor>(Descriptor);
	if (ChoiceDescriptor && !ChoiceDescriptor->Options.IsEmpty())
	{
		ChoiceRotator->PopulateTextLabels(ChoiceDescriptor->Options);
		const int32 Index = ChoiceDescriptor->SelectedIndex;
		ChoiceRotator->SetSelectedItem(ChoiceDescriptor->Options.IsValidIndex(Index) ? Index : 0);
	}
	else
	{
		ChoiceDescriptor = nullptr;
	}
	// Pooled confirmation dialogs may alternate between a message and a choice.
	BP_OnChoiceAvailabilityChanged(ChoiceDescriptor != nullptr);

	EntryBox_Buttons->Reset<UArenaButtonBase>([](UArenaButtonBase& Button)
	{
		Button.OnClicked().Clear();
	});
	DefaultFocusButton.Reset();
	ButtonActionBindings.Reset();
	bHasClosed = false;

	const bool bHasDeclineAction = Descriptor->ButtonActions.ContainsByPredicate([](const FConfirmationDialogAction& Action)
	{
		return Action.Result == ECommonMessagingResult::Declined;
	});

	for (const FConfirmationDialogAction& Action : Descriptor->ButtonActions)
	{
		FDataTableRowHandle ActionRow;

		switch(Action.Result)
		{
		case ECommonMessagingResult::Confirmed:
			ActionRow = ICommonInputModule::GetSettings().GetDefaultClickAction();
			break;
		case ECommonMessagingResult::Declined:
			ActionRow = ICommonInputModule::GetSettings().GetDefaultBackAction();
			break;
		case ECommonMessagingResult::Cancelled:
			ActionRow = CancelAction;
			break;
		default:
			ensure(false);
			continue;
		}

		UArenaButtonBase* Button = EntryBox_Buttons->CreateEntry<UArenaButtonBase>();
		if (const ULocalPlayer* LocalPlayer = GetOwningLocalPlayer())
		{
			if (LocalPlayer->ViewportClient)
			{
				Button->SetTriggeringInputAction(ActionRow);
			}
		}
		Button->OnClicked().AddUObject(this, &ThisClass::CloseConfirmationWindow, Action.Result);
		ButtonActionBindings.Emplace(Button, Action.Result);

		if (UArenaMenuNavButton* NavButton = Cast<UArenaMenuNavButton>(Button))
		{
			const bool bIsDestructiveConfirm = bHasDeclineAction && (Action.Result == ECommonMessagingResult::Confirmed);
			NavButton->SetNavMetadata(FText::GetEmpty(), Action.OptionalDisplayText, FText::GetEmpty(), bIsDestructiveConfirm);
		}
		else
		{
			Button->SetButtonText(Action.OptionalDisplayText);
		}

		if (Action.Result == ECommonMessagingResult::Declined || !DefaultFocusButton.IsValid())
		{
			DefaultFocusButton = Button;
		}
	}
	
	OnResultCallback = ResultCallback;
}

void UArenaConfirmationScreen::KillDialog()
{
	Super::KillDialog();
}

void UArenaConfirmationScreen::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	
	PreviousChoice->OnClicked().AddUObject(ChoiceRotator.Get(), &UCommonRotator::ShiftTextLeft);
	NextChoice->OnClicked().AddUObject(ChoiceRotator.Get(), &UCommonRotator::ShiftTextRight);
	ChoiceRotator->OnClicked().AddUObject(ChoiceRotator.Get(), &UCommonRotator::ShiftTextRight);

	Border_TapToCloseZone->OnMouseButtonDownEvent.BindDynamic(this, &UArenaConfirmationScreen::HandleTapToCloseZoneMouseButtonDown);
}

FReply UArenaConfirmationScreen::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (ChoiceDescriptor && !bHasClosed)
	{
		// Changing the value must not move focus away from the confirmation action.
		const FKey Key = InKeyEvent.GetKey();
		if (Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Gamepad_LeftStick_Left)
		{
			ChoiceRotator->ShiftTextLeft();
			return FReply::Handled();
		}
		if (Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Gamepad_LeftStick_Right)
		{
			ChoiceRotator->ShiftTextRight();
			return FReply::Handled();
		}
		if (Key == EKeys::Escape || Key == EKeys::Virtual_Gamepad_Back.GetVirtualKey())
		{
			if (!InKeyEvent.IsRepeat())
			{
				CloseConfirmationWindow(ECommonMessagingResult::Cancelled);
			}
			return FReply::Handled();
		}
	}

	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UArenaConfirmationScreen::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey PressedKey = InKeyEvent.GetKey();
	// CommonUI ignores Slate accept keys on SCommonButton by default; confirm the focused dialog button directly.
	if (!InKeyEvent.IsRepeat() && (PressedKey == EKeys::Enter || PressedKey == EKeys::SpaceBar))
	{
		for (const TPair<TWeakObjectPtr<UArenaButtonBase>, ECommonMessagingResult>& Binding : ButtonActionBindings)
		{
			if (const UArenaButtonBase* Button = Binding.Key.Get())
			{
				if (Button->IsInteractionEnabled() && (Button->HasAnyUserFocus() || Button->HasFocusedDescendants()))
				{
					CloseConfirmationWindow(Binding.Value);
					return FReply::Handled();
				}
			}
		}

		if (HasAnyUserFocus())
		{
			if (const UArenaButtonBase* DefaultButton = Cast<UArenaButtonBase>(DefaultFocusButton.Get()))
			{
				if (DefaultButton->IsInteractionEnabled())
				{
					for (const TPair<TWeakObjectPtr<UArenaButtonBase>, ECommonMessagingResult>& Binding : ButtonActionBindings)
					{
						if (Binding.Key.Get() == DefaultButton)
						{
							CloseConfirmationWindow(Binding.Value);
							return FReply::Handled();
						}
					}
				}
			}
		}
	}

	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

UWidget* UArenaConfirmationScreen::NativeGetDesiredFocusTarget() const
{
	if (UWidget* FocusTarget = DefaultFocusButton.Get())
	{
		return FocusTarget;
	}

	return Super::NativeGetDesiredFocusTarget();
}

void UArenaConfirmationScreen::CloseConfirmationWindow(ECommonMessagingResult Result)
{
	if (bHasClosed)
	{
		return;
	}

	bHasClosed = true;
	if (ChoiceDescriptor && Result == ECommonMessagingResult::Confirmed)
	{
		ChoiceDescriptor->SelectedIndex = ChoiceRotator->GetSelectedIndex();
	}
	const FCommonMessagingResultDelegate Callback = OnResultCallback;
	OnResultCallback.Unbind();
	DeactivateWidget();
	Callback.ExecuteIfBound(Result);

	// The callback may have already reused this pooled widget for another prompt.
	if (bHasClosed)
	{
		ChoiceDescriptor = nullptr;
	}
}


FEventReply UArenaConfirmationScreen::HandleTapToCloseZoneMouseButtonDown(FGeometry MyGeometry,
	const FPointerEvent& MouseEvent)
{
	FEventReply Reply;
	Reply.NativeReply = FReply::Unhandled();

	if (MouseEvent.IsTouchEvent() || MouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
	{
		CloseConfirmationWindow(ECommonMessagingResult::Declined);
		Reply.NativeReply = FReply::Handled();
	}

	return Reply;
}

#if WITH_EDITOR
void UArenaConfirmationScreen::ValidateCompiledDefaults(IWidgetCompilerLog& CompileLog) const
{
	if (CancelAction.IsNull())
	{
		CompileLog.Error(FText::Format(FText::FromString(TEXT("{0} has unset property: CancelAction.")), FText::FromString(GetName())));
	}
}
#endif

