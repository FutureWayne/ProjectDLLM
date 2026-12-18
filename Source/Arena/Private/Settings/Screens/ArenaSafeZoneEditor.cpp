// Copyright Ludens Studio. All Rights Reserved.

#include "Settings/Screens/ArenaSafeZoneEditor.h"

#include "CommonButtonBase.h"
#include "GameSettingValueScalar.h"
#include "Misc/App.h"
#include "Settings/ArenaSettingsLocal.h"
#include "Widgets/Layout/SSafeZone.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaSafeZoneEditor)

namespace
{
	constexpr float ScaleStep = 0.01f;
	constexpr float StickThreshold = 0.2f;
	constexpr float ScalePerSecond = 0.5f;
}

void UArenaSafeZoneEditor::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	Button_Done->OnClicked().AddUObject(this, &ThisClass::HandleDoneClicked);
	Button_Back->OnClicked().AddUObject(this, &ThisClass::HandleBackClicked);
}

void UArenaSafeZoneEditor::NativeOnActivated()
{
	Super::NativeOnActivated();
	PreviewScale(UArenaSettingsLocal::Get()->GetSafeZone());
}

void UArenaSafeZoneEditor::NativeOnDeactivated()
{
	// Cancel and external stack removal must both discard a live preview.
	UArenaSettingsLocal::Get()->ApplySafeZoneScale();
	ValueSetting.Reset();
	Super::NativeOnDeactivated();
}

bool UArenaSafeZoneEditor::ExecuteActionForSetting_Implementation(FGameplayTag ActionTag, UGameSetting* InSetting)
{
	const TArray<UGameSetting*> Values = InSetting ? InSetting->GetChildSettings() : TArray<UGameSetting*>();
	ValueSetting = Values.IsEmpty() ? nullptr : Cast<UGameSettingValueScalar>(Values[0]);
	return ValueSetting.IsValid();
}

void UArenaSafeZoneEditor::PreviewScale(float NewScale)
{
	PreviewValue = FMath::Clamp(NewScale, 0.0f, 1.0f);
	SSafeZone::SetGlobalSafeZoneScale(PreviewValue);
	FNumberFormattingOptions Format;
	Format.SetMaximumFractionalDigits(0);
	OnCalibrationChanged(PreviewValue, FText::AsPercent(PreviewValue, &Format), bCanCancel);
}

UWidget* UArenaSafeZoneEditor::NativeGetDesiredFocusTarget() const
{
	return Button_Done;
}

bool UArenaSafeZoneEditor::NativeOnHandleBackAction()
{
	HandleBackClicked();
	return true;
}

FNavigationReply UArenaSafeZoneEditor::NativeOnNavigation(const FGeometry& Geometry, const FNavigationEvent& Event, const FNavigationReply& DefaultReply)
{
	// Focused Slate buttons convert the first stick deflection to a navigation request.
	switch (Event.GetNavigationType())
	{
	case EUINavigation::Up:
		PreviewScale(PreviewValue + ScaleStep);
		break;
	case EUINavigation::Down:
		PreviewScale(PreviewValue - ScaleStep);
		break;
	case EUINavigation::Left:
	case EUINavigation::Previous:
		return FNavigationReply::Explicit(Button_Done->GetCachedWidget());
	case EUINavigation::Right:
	case EUINavigation::Next:
		if (bCanCancel)
		{
			return FNavigationReply::Explicit(Button_Back->GetCachedWidget());
		}
		break;
	default:
		break;
	}
	return FNavigationReply::Stop();
}

FReply UArenaSafeZoneEditor::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Up || Key == EKeys::Gamepad_DPad_Up)
	{
		PreviewScale(PreviewValue + ScaleStep);
		return FReply::Handled();
	}
	if (Key == EKeys::Down || Key == EKeys::Gamepad_DPad_Down)
	{
		PreviewScale(PreviewValue - ScaleStep);
		return FReply::Handled();
	}
	const bool bCancelFocused = Button_Back->HasAnyUserFocus() || Button_Back->HasFocusedDescendants();
	if (Key == EKeys::Left || Key == EKeys::Gamepad_DPad_Left || Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right || Key == EKeys::Tab)
	{
		const bool bSelectCancel = Key == EKeys::Tab ? !bCancelFocused : (Key == EKeys::Right || Key == EKeys::Gamepad_DPad_Right);
		UCommonButtonBase* Choice = bCanCancel && bSelectCancel ? Button_Back.Get() : Button_Done.Get();
		Choice->SetUserFocus(GetOwningPlayer());
		return FReply::Handled();
	}
	if (!InKeyEvent.IsRepeat() && (Key == EKeys::Enter || Key == EKeys::SpaceBar || Key == EKeys::Virtual_Gamepad_Accept.GetVirtualKey()))
	{
		if (bCancelFocused)
		{
			HandleBackClicked();
		}
		else
		{
			HandleDoneClicked();
		}
		return FReply::Handled();
	}
	return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent);
}

FReply UArenaSafeZoneEditor::NativeOnAnalogValueChanged(const FGeometry& InGeometry, const FAnalogInputEvent& InAnalogEvent)
{
	const float Axis = InAnalogEvent.GetAnalogValue();
	if (InAnalogEvent.GetKey() == EKeys::Gamepad_LeftY && FMath::Abs(Axis) >= StickThreshold)
	{
		const float DeltaTime = static_cast<float>(FApp::GetDeltaTime());
		PreviewScale(PreviewValue + Axis * ScalePerSecond * DeltaTime);
		return FReply::Handled();
	}
	return Super::NativeOnAnalogValueChanged(InGeometry, InAnalogEvent);
}

FReply UArenaSafeZoneEditor::NativeOnMouseWheel(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	PreviewScale(PreviewValue + InMouseEvent.GetWheelDelta() * ScaleStep);
	return FReply::Handled();
}

void UArenaSafeZoneEditor::HandleBackClicked()
{
	if (bCanCancel && IsActivated())
	{
		DeactivateWidget();
	}
}

void UArenaSafeZoneEditor::HandleDoneClicked()
{
	if (!IsActivated())
	{
		return;
	}

	if (ValueSetting.IsValid())
	{
		ValueSetting->SetValue(PreviewValue);
	}
	else
	{
		UArenaSettingsLocal::Get()->SetSafeZone(PreviewValue);
	}
	OnSafeZoneSet.Broadcast();
	DeactivateWidget();
}
