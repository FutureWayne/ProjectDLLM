// Copyright Epic Games, Inc. All Rights Reserved.

#include "Widgets/GameSettingListEntry.h"

#include "AnalogSlider.h"
#include "Blueprint/WidgetTree.h"
#include "CommonButtonBase.h"
#include "CommonInputSubsystem.h"
#include "CommonInputTypeEnum.h"
#include "CommonTextBlock.h"
#include "Components/ListView.h"
#include "GameSettingAction.h"
#include "GameSettingCollection.h"
#include "GameSettingValueDiscrete.h"
#include "GameSettingValueScalar.h"
#include "Layout/WidgetPath.h"
#include "Widgets/GameSettingListView.h"
#include "Widgets/Misc/GameSettingRotator.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(GameSettingListEntry)

class SWidget;
struct FGeometry;

#define LOCTEXT_NAMESPACE "GameSetting"

//////////////////////////////////////////////////////////////////////////
// UGameSettingListEntryBase
//////////////////////////////////////////////////////////////////////////

void UGameSettingListEntryBase::SetSetting(UGameSetting* InSetting)
{
	if (Setting)
	{
		Setting->OnSettingEditConditionChangedEvent.RemoveAll(this);
		Setting->OnSettingChangedEvent.RemoveAll(this);
	}

	Setting = InSetting;
	Setting->OnSettingEditConditionChangedEvent.AddUObject(this, &ThisClass::HandleEditConditionChanged);
	Setting->OnSettingChangedEvent.AddUObject(this, &ThisClass::HandleSettingChanged);

	HandleEditConditionChanged(Setting);
}

void UGameSettingListEntryBase::SetDisplayNameOverride(const FText& OverrideName)
{
	DisplayNameOverride = OverrideName;
}

void UGameSettingListEntryBase::NativeOnEntryReleased()
{
	StopAllAnimations();

	if (Background)
	{
		Background->StopAllAnimations();
	}

	if (ensure(Setting))
	{
		Setting->OnSettingEditConditionChangedEvent.RemoveAll(this);
		Setting->OnSettingChangedEvent.RemoveAll(this);
	}

	Setting = nullptr;
	DisplayNameOverride = FText::GetEmpty();
	IUserObjectListEntry::NativeOnEntryReleased();
}

void UGameSettingListEntryBase::NativeOnItemSelectionChanged(bool bIsSelected)
{
	IUserObjectListEntry::NativeOnItemSelectionChanged(bIsSelected);
	if (Setting)
	{
		OnEntryStateChanged(bIsSelected, Setting->GetEditState().IsEnabled());
	}
}

void UGameSettingListEntryBase::HandleSettingChanged(UGameSetting* InSetting, EGameSettingChangeReason Reason)
{
	if (!bSuspendChangeUpdates)
	{
		OnSettingChanged();
	}
}

void UGameSettingListEntryBase::OnSettingChanged()
{
	// No-Op
}

void UGameSettingListEntryBase::HandleEditConditionChanged(UGameSetting* InSetting)
{
	const FGameSettingEditableState EditableState = Setting->GetEditState();
	RefreshEditableState(EditableState);

	// Slate associates the row with its item only after the entry generator returns.
	const UListView* ListView = Cast<UListView>(GetOwningListView());
	OnEntryStateChanged(ListView && ListView->IsItemSelected(Setting.Get()), EditableState.IsEnabled());
}

void UGameSettingListEntryBase::RefreshEditableState(const FGameSettingEditableState& InEditableState)
{
	// No-Op
}

void UGameSettingListEntryBase::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	Super::NativeOnMouseEnter(InGeometry, InMouseEvent);

	if (!Setting || !Setting->GetEditState().IsEnabled() || InMouseEvent.IsTouchEvent()
		|| !InMouseEvent.GetPressedButtons().IsEmpty())
	{
		return;
	}

	// Nested CommonUI buttons play their own hover sound from the same pointer route.
	if (const FWidgetPath* Path = InMouseEvent.GetEventPath(); Path && WidgetTree)
	{
		bool bOverButton = false;
		WidgetTree->ForEachWidget([Path, &bOverButton](UWidget* Widget)
		{
			if (!bOverButton && Widget->IsA<UCommonButtonBase>())
			{
				const TSharedPtr<SWidget> SlateButton = Widget->GetCachedWidget();
				bOverButton = SlateButton && Path->ContainsWidget(SlateButton.Get());
			}
		});
		if (bOverButton)
		{
			return;
		}
	}

	PlayEntrySound(EGameSettingEntrySound::Hovered, InMouseEvent.GetUserIndex());
}

void UGameSettingListEntryBase::PlayEntrySound(EGameSettingEntrySound Sound, int32 UserIndex)
{
	if (UGameSettingListView* ListView = Cast<UGameSettingListView>(GetOwningListView()))
	{
		ListView->PlayEntrySound(Setting.Get(), Sound, UserIndex);
	}
}

FReply UGameSettingListEntryBase::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	// CommonUI can let keyboard accept bubble past the focused button.
	if (Setting && Setting->GetEditState().IsEnabled() && !InKeyEvent.IsRepeat()
		&& (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Virtual_Gamepad_Accept.GetVirtualKey()))
	{
		UCommonButtonBase* FocusedButton = nullptr;
		WidgetTree->ForEachWidget([&FocusedButton](UWidget* Widget)
		{
			UCommonButtonBase* Button = Cast<UCommonButtonBase>(Widget);
			if (Button && Button->IsInteractionEnabled() && (Button->HasAnyUserFocus() || Button->HasFocusedDescendants()))
			{
				FocusedButton = Button;
			}
		});
		if (FocusedButton)
		{
			PlayEntrySound(EGameSettingEntrySound::Clicked, InKeyEvent.GetUserIndex());
			FocusedButton->OnClicked().Broadcast();
			return FReply::Handled();
		}
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

FReply UGameSettingListEntryBase::NativeOnFocusReceived(const FGeometry& InGeometry, const FFocusEvent& InFocusEvent)
{
	const UCommonInputSubsystem* InputSubsystem = GetInputSubsystem();
	if (InputSubsystem && InputSubsystem->GetCurrentInputType() != ECommonInputType::Touch)
	{
		if (UWidget* PrimaryFocus = GetPrimaryGamepadFocusWidget())
		{
			TSharedPtr<SWidget> WidgetToFocus = PrimaryFocus->GetCachedWidget();
			if (WidgetToFocus.IsValid() && WidgetToFocus->IsEnabled() && Setting && Setting->GetEditState().IsEnabled())
			{
				return FReply::Handled().SetUserFocus(WidgetToFocus.ToSharedRef(), InFocusEvent.GetCause());
			}
		}
	}

	return FReply::Unhandled();
}

//////////////////////////////////////////////////////////////////////////
// UGameSettingListEntry_Setting
//////////////////////////////////////////////////////////////////////////

void UGameSettingListEntry_Setting::SetSetting(UGameSetting* InSetting)
{
	Super::SetSetting(InSetting);

	Text_SettingName->SetText(DisplayNameOverride.IsEmpty() ? Setting->GetDisplayName() : DisplayNameOverride);
	Text_SettingName->SetVisibility(InSetting->GetDisplayNameVisibility());
}

//////////////////////////////////////////////////////////////////////////
// UGameSettingListEntrySetting_Discrete
//////////////////////////////////////////////////////////////////////////

void UGameSettingListEntrySetting_Discrete::SetSetting(UGameSetting* InSetting)
{
	DiscreteSetting = Cast<UGameSettingValueDiscrete>(InSetting);

	Super::SetSetting(InSetting);
	
	Refresh();
}

void UGameSettingListEntrySetting_Discrete::Refresh()
{
	if (ensure(DiscreteSetting))
	{
		const TArray<FText> Options = DiscreteSetting->GetDiscreteOptions();
		if (Options.IsEmpty())
		{
			return;
		}

		Rotator_SettingValue->PopulateTextLabels(Options);
		const int32 Index = DiscreteSetting->GetDiscreteOptionIndex();
		Rotator_SettingValue->SetSelectedItem(Options.IsValidIndex(Index) ? Index : 0);
		Rotator_SettingValue->SetDefaultOption(DiscreteSetting->GetDiscreteOptionDefaultIndex());
	}
}

void UGameSettingListEntrySetting_Discrete::RefreshEditableState(const FGameSettingEditableState& InEditableState)
{
	Super::RefreshEditableState(InEditableState);

	const bool bLocalIsEnabled = InEditableState.IsEnabled();
	Button_Decrease->SetIsEnabled(bLocalIsEnabled);
	Rotator_SettingValue->SetIsEnabled(bLocalIsEnabled);
	Button_Increase->SetIsEnabled(bLocalIsEnabled);
	Panel_Value->SetIsEnabled(bLocalIsEnabled);
}

void UGameSettingListEntrySetting_Discrete::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Rotator_SettingValue->OnClicked().AddUObject(this, &ThisClass::HandleOptionIncrease);
	Rotator_SettingValue->OnRotatedEvent.AddUObject(this, &ThisClass::HandleRotatorChangedValue);
	Button_Decrease->OnClicked().AddUObject(this, &ThisClass::HandleOptionDecrease);
	Button_Increase->OnClicked().AddUObject(this, &ThisClass::HandleOptionIncrease);
}

void UGameSettingListEntrySetting_Discrete::NativeOnEntryReleased()
{
	Super::NativeOnEntryReleased();

	DiscreteSetting = nullptr;
}

void UGameSettingListEntrySetting_Discrete::HandleOptionDecrease()
{
	if (!DiscreteSetting || !DiscreteSetting->GetEditState().IsEnabled() || DiscreteSetting->GetDiscreteOptions().Num() < 2)
	{
		return;
	}
	Rotator_SettingValue->ShiftTextLeft();
	DiscreteSetting->SetDiscreteOptionByIndex(Rotator_SettingValue->GetSelectedIndex());
}

void UGameSettingListEntrySetting_Discrete::HandleOptionIncrease()
{
	if (!DiscreteSetting || !DiscreteSetting->GetEditState().IsEnabled() || DiscreteSetting->GetDiscreteOptions().Num() < 2)
	{
		return;
	}
	Rotator_SettingValue->ShiftTextRight();
	DiscreteSetting->SetDiscreteOptionByIndex(Rotator_SettingValue->GetSelectedIndex());
}

void UGameSettingListEntrySetting_Discrete::HandleRotatorChangedValue(int32 Value, bool bUserInitiated)
{
	if (bUserInitiated && DiscreteSetting && DiscreteSetting->GetEditState().IsEnabled() && DiscreteSetting->GetDiscreteOptions().Num() > 1)
	{
		DiscreteSetting->SetDiscreteOptionByIndex(Value);
	}
}

void UGameSettingListEntrySetting_Discrete::OnSettingChanged()
{
	Refresh();
}

void UGameSettingListEntrySetting_Discrete::HandleEditConditionChanged(UGameSetting* InSetting)
{
	const bool bWasEnabled = Rotator_SettingValue->GetIsEnabled();
	Super::HandleEditConditionChanged(InSetting);
	Refresh();

	// A temporary lock, such as a device swap, can leave focus on the row itself.
	APlayerController* Player = GetOwningPlayer();
	if (!bWasEnabled && Rotator_SettingValue->GetIsEnabled() && Player && HasUserFocus(Player))
	{
		Rotator_SettingValue->SetUserFocus(Player);
	}
}


//////////////////////////////////////////////////////////////////////////
// UGameSettingListEntrySetting_Scalar
//////////////////////////////////////////////////////////////////////////

void UGameSettingListEntrySetting_Scalar::SetSetting(UGameSetting* InSetting)
{
	ScalarSetting = Cast<UGameSettingValueScalar>(InSetting);

	Super::SetSetting(InSetting);

	Refresh();
}

void UGameSettingListEntrySetting_Scalar::Refresh()
{
	if (ensure(ScalarSetting))
	{
		// USlider::SetValue also broadcasts for programmatic changes.
		TGuardValue<bool> Suspend(bSuspendChangeUpdates, true);
		const float Value = ScalarSetting->GetValueNormalized();

		Slider_SettingValue->SetValue(Value);
		Slider_SettingValue->SetStepSize(ScalarSetting->GetNormalizedStepSize());
		Text_SettingValue->SetText(ScalarSetting->GetFormattedText());

		TOptional<double> DefaultValue = ScalarSetting->GetDefaultValueNormalized();
		OnDefaultValueChanged(DefaultValue.IsSet() ? DefaultValue.GetValue() : -1.0);

		OnValueChanged(Value);
	}
}

void UGameSettingListEntrySetting_Scalar::OnSettingChanged()
{
	Refresh();
}

void UGameSettingListEntrySetting_Scalar::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Slider_SettingValue->OnValueChanged.AddDynamic(this, &ThisClass::HandleSliderValueChanged);

	Slider_SettingValue->OnMouseCaptureBegin.AddDynamic(this, &ThisClass::HandleSliderCaptureStarted);
	Slider_SettingValue->OnControllerCaptureBegin.AddDynamic(this, &ThisClass::HandleSliderCaptureStarted);
	Slider_SettingValue->OnMouseCaptureEnd.AddDynamic(this, &ThisClass::HandleSliderCaptureEnded);
	Slider_SettingValue->OnControllerCaptureEnd.AddDynamic(this, &ThisClass::HandleSliderCaptureEnded);
}

void UGameSettingListEntrySetting_Scalar::NativeOnEntryReleased()
{
	Super::NativeOnEntryReleased();

	ScalarSetting = nullptr;
}

void UGameSettingListEntrySetting_Scalar::HandleSliderValueChanged(float Value)
{
	if (bSuspendChangeUpdates)
	{
		return;
	}

	TGuardValue<bool> Suspend(bSuspendChangeUpdates, true);

	if (ensure(ScalarSetting))
	{
		ScalarSetting->SetValueNormalized(Value);
		Value = ScalarSetting->GetValueNormalized();

		Slider_SettingValue->SetValue(Value);
		Text_SettingValue->SetText(ScalarSetting->GetFormattedText());

		OnValueChanged(Value);
	}
}

void UGameSettingListEntrySetting_Scalar::HandleSliderCaptureStarted()
{
	PlayEntrySound(EGameSettingEntrySound::Clicked);
}

void UGameSettingListEntrySetting_Scalar::HandleSliderCaptureEnded()
{
	TGuardValue<bool> Suspend(bSuspendChangeUpdates, true);

	//commit?
}

void UGameSettingListEntrySetting_Scalar::RefreshEditableState(const FGameSettingEditableState& InEditableState)
{
	Super::RefreshEditableState(InEditableState);

	const bool bLocalIsEnabled = InEditableState.IsEnabled();
	Slider_SettingValue->SetIsEnabled(bLocalIsEnabled);
	Panel_Value->SetIsEnabled(bLocalIsEnabled);
}

//////////////////////////////////////////////////////////////////////////
// UGameSettingListEntrySetting_Action
//////////////////////////////////////////////////////////////////////////

void UGameSettingListEntrySetting_Action::SetSetting(UGameSetting* InSetting)
{
	Super::SetSetting(InSetting);

	ActionSetting = Cast<UGameSettingAction>(InSetting);
	if (ensure(ActionSetting))
	{
		OnSettingAssigned(ActionSetting->GetActionText());
	}
}

void UGameSettingListEntrySetting_Action::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Button_Action->OnClicked().AddUObject(this, &ThisClass::HandleActionButtonClicked);
}

void UGameSettingListEntrySetting_Action::NativeOnEntryReleased()
{
	Super::NativeOnEntryReleased();

	ActionSetting = nullptr;
}

void UGameSettingListEntrySetting_Action::RefreshEditableState(const FGameSettingEditableState& InEditableState)
{
	Super::RefreshEditableState(InEditableState);

	const bool bLocalIsEnabled = InEditableState.IsEnabled();
	Button_Action->SetIsEnabled(bLocalIsEnabled);
}

void UGameSettingListEntrySetting_Action::HandleActionButtonClicked()
{
	ActionSetting->ExecuteAction();
}

//////////////////////////////////////////////////////////////////////////
// UGameSettingListEntrySetting_Navigation
//////////////////////////////////////////////////////////////////////////

void UGameSettingListEntrySetting_Navigation::SetSetting(UGameSetting* InSetting)
{
	CollectionSetting = Cast<UGameSettingCollectionPage>(InSetting);

	Super::SetSetting(InSetting);

	if (ensure(CollectionSetting))
	{
		OnSettingAssigned(CollectionSetting->GetNavigationText());
	}
}

void UGameSettingListEntrySetting_Navigation::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	Button_Navigate->OnClicked().AddUObject(this, &ThisClass::HandleNavigationButtonClicked);
}

void UGameSettingListEntrySetting_Navigation::NativeOnEntryReleased()
{
	Super::NativeOnEntryReleased();

	CollectionSetting = nullptr;
}

void UGameSettingListEntrySetting_Navigation::RefreshEditableState(const FGameSettingEditableState& InEditableState)
{
	Super::RefreshEditableState(InEditableState);

	const bool bLocalIsEnabled = InEditableState.IsEnabled();
	Button_Navigate->SetIsEnabled(bLocalIsEnabled);
}

void UGameSettingListEntrySetting_Navigation::HandleNavigationButtonClicked()
{
	CollectionSetting->ExecuteNavigation();
}

#undef LOCTEXT_NAMESPACE
