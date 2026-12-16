// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaBoundActionButton.h"

#include "Input/UIActionBinding.h"

UArenaBoundActionButton::UArenaBoundActionButton(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	DestructiveActionNames.Add(FName(TEXT("LobbyLeave")));
}

void UArenaBoundActionButton::NativePreConstruct()
{
	Super::NativePreConstruct();

	BP_OnDestructiveStateChanged(bIsDestructive);
}

void UArenaBoundActionButton::NativeConstruct()
{
	Super::NativeConstruct();

	BP_OnDestructiveStateChanged(bIsDestructive);
}

void UArenaBoundActionButton::NativeOnCurrentTextStyleChanged()
{
	Super::NativeOnCurrentTextStyleChanged();

	BP_OnDestructiveStateChanged(bIsDestructive);
}

void UArenaBoundActionButton::UpdateInputActionWidget()
{
	Super::UpdateInputActionWidget();

	BP_OnDestructiveStateChanged(bIsDestructive);
}

void UArenaBoundActionButton::SetRepresentedAction(FUIActionBindingHandle InBindingHandle)
{
	static const FName LobbyControlsName(TEXT("LobbyControls"));
	const bool bWasLobbyControls = RepresentedActionName == LobbyControlsName;
	RepresentedActionName = NAME_None;
	if (TSharedPtr<FUIActionBinding> Binding = FUIActionBinding::FindBinding(InBindingHandle))
	{
		RepresentedActionName = !Binding->LegacyActionTableRow.IsNull()
			? Binding->LegacyActionTableRow.RowName
			: Binding->ActionName;
	}
	else if (InBindingHandle.IsValid())
	{
		RepresentedActionName = InBindingHandle.GetActionName();
	}

	bIsDestructive = (RepresentedActionName != NAME_None)
		&& DestructiveActionNames.Contains(RepresentedActionName);

	Super::SetRepresentedAction(InBindingHandle);

	// The guest has no primary button. Only the Controls action should take
	// initial focus. Restore the class default when the bar recycles the entry.
	const bool bIsLobbyControls = RepresentedActionName == LobbyControlsName;
	if (bIsLobbyControls || bWasLobbyControls)
	{
		SetIsFocusable(bIsLobbyControls || GetClass()->GetDefaultObject<UArenaBoundActionButton>()->GetIsFocusable());
	}

	BP_OnDestructiveStateChanged(bIsDestructive);
}

void UArenaBoundActionButton::SetIsDestructive(bool bInIsDestructive)
{
	bIsDestructive = bInIsDestructive;
	BP_OnDestructiveStateChanged(bIsDestructive);
}
