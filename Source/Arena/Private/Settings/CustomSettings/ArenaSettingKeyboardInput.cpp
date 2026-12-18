// Copyright Ludens Studio. All Rights Reserved.

#include "Settings/CustomSettings/ArenaSettingKeyboardInput.h"

#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "InputAction.h"
#include "InputMappingContext.h"

#include UE_INLINE_GENERATED_CPP_BY_NAME(ArenaSettingKeyboardInput)

#define LOCTEXT_NAMESPACE "ArenaSettings"

namespace
{
	FText GetBindingName(const FPlayerKeyMapping& Mapping)
	{
		if (!Mapping.GetDisplayName().IsEmpty())
		{
			return Mapping.GetDisplayName();
		}

		return FText::FromString(FName::NameToDisplayString(Mapping.GetMappingName().ToString(), false));
	}
}

UArenaSettingKeyboardInput::UArenaSettingKeyboardInput()
{
	bReportAnalytics = false;
}

bool UArenaSettingKeyboardInput::InitializeInputData(const UEnhancedPlayerMappableKeyProfile& Profile, const FKeyMappingRow& Row)
{
	// Keyboard, touch and controller defaults can occupy different slots in the same action row.
	TArray<const FPlayerKeyMapping*> KeyboardMappings;
	for (const FPlayerKeyMapping& Mapping : Row.Mappings)
	{
		const FKey Key = Mapping.GetDefaultKey().IsValid() ? Mapping.GetDefaultKey() : Mapping.GetCurrentKey();
		if (!Key.IsGamepadKey() && !Key.IsTouch() && !Key.IsAxis3D() && !Key.IsAxis2D() && !Key.IsAxis1D())
		{
			KeyboardMappings.Add(&Mapping);
		}
	}

	if (KeyboardMappings.IsEmpty())
	{
		return false;
	}

	KeyboardMappings.Sort([](const FPlayerKeyMapping& A, const FPlayerKeyMapping& B)
	{
		return A.GetSlot() < B.GetSlot();
	});

	const FPlayerKeyMapping& Primary = *KeyboardMappings[0];
	ProfileId = Profile.GetProfileIdString();
	ActionMappingName = Primary.GetMappingName();
	SetDevName(FName(TEXT("KBM_Input_") + ActionMappingName.ToString()));
	SetDisplayName(GetBindingName(Primary));
	SetDescriptionRichText(LOCTEXT("BindingDetails", "Choose either key to rebind this action. Clear removes both keys. Reset restores the original bindings."));

	for (const FPlayerKeyMapping* Mapping : KeyboardMappings)
	{
		Bindings.Add({Mapping->GetSlot(), Mapping->GetHardwareDeviceId().HardwareDeviceIdentifier, Mapping->GetCurrentKey()});
		if (Bindings.Num() == 2)
		{
			return true;
		}
	}

	for (uint8 Slot = 0; Slot < static_cast<uint8>(EPlayerMappableKeySlot::Unspecified); ++Slot)
	{
		FMapPlayerKeyArgs Args;
		Args.MappingName = ActionMappingName;
		Args.HardwareDeviceId = Bindings[0].DeviceId;
		Args.Slot = static_cast<EPlayerMappableKeySlot>(Slot);
		if (!Profile.FindKeyMapping(Args))
		{
			Bindings.Add({Args.Slot, Args.HardwareDeviceId, EKeys::Invalid});
			return true;
		}
	}

	return false;
}

UEnhancedInputUserSettings* UArenaSettingKeyboardInput::GetUserSettings() const
{
	const UEnhancedInputLocalPlayerSubsystem* Subsystem = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(LocalPlayer);
	return Subsystem ? Subsystem->GetUserSettings() : nullptr;
}

const FPlayerKeyMapping* UArenaSettingKeyboardInput::FindMapping(int32 Index) const
{
	const UEnhancedInputUserSettings* Settings = GetUserSettings();
	const UEnhancedPlayerMappableKeyProfile* Profile = Settings ? Settings->GetKeyProfileWithId(ProfileId) : nullptr;
	if (!Profile || !Bindings.IsValidIndex(Index))
	{
		return nullptr;
	}

	FMapPlayerKeyArgs Args;
	Args.MappingName = ActionMappingName;
	Args.Slot = Bindings[Index].Slot;
	Args.HardwareDeviceId = Bindings[Index].DeviceId;
	return Profile->FindKeyMapping(Args);
}

FKey UArenaSettingKeyboardInput::GetKey(int32 Index) const
{
	const FPlayerKeyMapping* Mapping = FindMapping(Index);
	return Mapping ? Mapping->GetCurrentKey() : EKeys::Invalid;
}

FText UArenaSettingKeyboardInput::GetKeyText(int32 Index) const
{
	const FKey Key = GetKey(Index);
	return Key.IsValid() ? Key.GetDisplayName(true) : LOCTEXT("Unbound", "Unbound");
}

void UArenaSettingKeyboardInput::StoreInitial()
{
	for (int32 Index = 0; Index < Bindings.Num(); ++Index)
	{
		Bindings[Index].InitialKey = GetKey(Index);
	}
}

bool UArenaSettingKeyboardInput::HasChangedFromInitial() const
{
	for (int32 Index = 0; Index < Bindings.Num(); ++Index)
	{
		if (GetKey(Index) != Bindings[Index].InitialKey)
		{
			return true;
		}
	}
	return false;
}

void UArenaSettingKeyboardInput::ResetToDefault()
{
	bool bChanged = false;
	for (int32 Index = 0; Index < Bindings.Num(); ++Index)
	{
		if (const FPlayerKeyMapping* Mapping = FindMapping(Index))
		{
			bChanged |= SetKey(Index, Mapping->GetDefaultKey());
		}
	}

	if (bChanged)
	{
		NotifySettingChanged(EGameSettingChangeReason::ResetToDefault);
	}
}

void UArenaSettingKeyboardInput::RestoreToInitial()
{
	for (int32 Index = 0; Index < Bindings.Num(); ++Index)
	{
		SetKey(Index, Bindings[Index].InitialKey);
	}
	NotifySettingChanged(EGameSettingChangeReason::RestoreToInitial);
}

bool UArenaSettingKeyboardInput::SetKey(int32 Index, FKey Key)
{
	UEnhancedInputUserSettings* Settings = GetUserSettings();
	if (!Settings || !Bindings.IsValidIndex(Index) || Key.IsGamepadKey() || Key.IsTouch() || GetKey(Index) == Key)
	{
		return false;
	}

	FMapPlayerKeyArgs Args;
	Args.ProfileIdString = ProfileId;
	Args.MappingName = ActionMappingName;
	Args.Slot = Bindings[Index].Slot;
	Args.HardwareDeviceId = Bindings[Index].DeviceId;
	Args.NewKey = Key;

	FGameplayTagContainer Failures;
	Settings->MapPlayerKey(Args, Failures);
	return Failures.IsEmpty() && GetKey(Index) == Key;
}

bool UArenaSettingKeyboardInput::ChangeBinding(int32 Index, FKey NewKey)
{
	if (!SetKey(Index, NewKey))
	{
		return false;
	}

	const int32 OtherIndex = 1 - Index;
	if (NewKey.IsValid() && GetKey(OtherIndex) == NewKey)
	{
		SetKey(OtherIndex, EKeys::Invalid);
	}

	NotifySettingChanged(EGameSettingChangeReason::Change);
	return true;
}

TArray<FText> UArenaSettingKeyboardInput::GetConflictingActions(FKey Key) const
{
	TArray<FText> Actions;
	const UEnhancedInputUserSettings* Settings = GetUserSettings();
	if (const UEnhancedPlayerMappableKeyProfile* Profile = Settings ? Settings->GetKeyProfileWithId(ProfileId) : nullptr)
	{
		TArray<FName> Names;
		Profile->GetMappingNamesForKey(Key, Names);
		Names.Sort(FNameLexicalLess());
		for (FName Name : Names)
		{
			const FKeyMappingRow* Row = Profile->FindKeyMappingRow(Name);
			if (Name != ActionMappingName && Row && Row->HasAnyMappings())
			{
				Actions.Add(GetBindingName(*Row->Mappings.begin()));
			}
		}

		// Fixed mappings such as movement are not represented in the player's remappable profile.
		TSet<const UInputAction*> FixedActions;
		for (const UInputMappingContext* Context : Settings->GetRegisteredInputMappingContexts())
		{
			if (!Context)
			{
				continue;
			}
			for (const FEnhancedActionKeyMapping& Mapping : Context->GetMappings())
			{
				const UInputAction* Action = Mapping.Action;
				if (Action && Mapping.Key == Key && !Mapping.IsPlayerMappable() && !FixedActions.Contains(Action))
				{
					FixedActions.Add(Action);
					Actions.Add(Action->ActionDescription.IsEmpty() ? LOCTEXT("FixedAction", "a fixed control") : Action->ActionDescription);
				}
			}
		}
	}
	return Actions;
}

bool UArenaSettingKeyboardInput::IsMappingCustomized() const
{
	for (int32 Index = 0; Index < Bindings.Num(); ++Index)
	{
		const FPlayerKeyMapping* Mapping = FindMapping(Index);
		if (Mapping && Mapping->IsCustomized())
		{
			return true;
		}
	}
	return false;
}

#undef LOCTEXT_NAMESPACE
