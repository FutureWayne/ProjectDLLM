// Fill out your copyright notice in the Description page of Project Settings.


#include "UI/Widget/OverheadWidget.h"

#include "Components/TextBlock.h"
#include "GameFramework/PlayerState.h"

#define LOCTEXT_NAMESPACE "ArenaOverhead"

namespace ArenaOverhead
{
	FText GetRoleText(ENetRole Role)
	{
		switch (Role)
		{
			case ROLE_Authority:
				return LOCTEXT("Authority", "Authority");
			case ROLE_AutonomousProxy:
				return LOCTEXT("Autonomous", "Autonomous Proxy");
			case ROLE_SimulatedProxy:
				return LOCTEXT("Simulated", "Simulated Proxy");
			default:
				return LOCTEXT("NoRole", "None");
		}
	}
}

void UOverheadWidget::SetDisplayText(const FText& Text)
{
	if (DisplayText)
	{
		DisplayText->SetText(Text);
	}
}

void UOverheadWidget::ShowPlayerNetRole(APawn* InPawn)
{
	if (InPawn)
	{
		SetDisplayText(FText::FormatNamed(LOCTEXT("RemoteRole", "Remote Role: {Role}"),
			TEXT("Role"), ArenaOverhead::GetRoleText(InPawn->GetRemoteRole())));
	}
}

void UOverheadWidget::ShowPlayerLocalRole(APawn* InPawn)
{
	if (InPawn)
	{
		SetDisplayText(FText::FormatNamed(LOCTEXT("LocalRole", "Local Role: {Role}"),
			TEXT("Role"), ArenaOverhead::GetRoleText(InPawn->GetLocalRole())));
	}
}

void UOverheadWidget::ShowPlayerName(APawn* InPawn)
{
	if (const APlayerState* PlayerState = InPawn ? InPawn->GetPlayerState() : nullptr)
	{
		SetDisplayText(FText::FormatNamed(LOCTEXT("PlayerName", "Name: {Name}"),
			TEXT("Name"), FText::FromString(PlayerState->GetPlayerName())));
	}
}

void UOverheadWidget::NativeDestruct()
{
	RemoveFromParent();
	Super::NativeDestruct();
}

#undef LOCTEXT_NAMESPACE
