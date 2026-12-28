// Copyright Ludens Studio. All Rights Reserved.


#include "UI/HUD/ArenaHUD.h"

#include "Blueprint/UserWidget.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "CommonActivatableWidget.h"
#include "CommonUIExtensions.h"
#include "GameFramework/PlayerController.h"
#include "NativeGameplayTags.h"
#include "UI/ArenaCombatUISettings.h"
#include "UI/ArenaReticleWidget.h"
#include "UI/Widget/ArenaCombatHint.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UI_LAYER_GAME, "UI.Layer.Game");

void AArenaHUD::ShowEnemyHit(EArenaHitFeedbackType FeedbackType)
{
	TArray<UUserWidget*> Widgets;
	UWidgetBlueprintLibrary::GetAllWidgetsOfClass(this, Widgets, UArenaReticleWidget::StaticClass(), false);
	for (UUserWidget* Widget : Widgets)
	{
		if (Widget->GetOwningPlayer() == GetOwningPlayerController() && Widget->IsVisible())
		{
			CastChecked<UArenaReticleWidget>(Widget)->ShowEnemyHit(FeedbackType);
		}
	}
}

void AArenaHUD::AddOverlayWidget()
{
	ULocalPlayer* LocalPlayer = nullptr;
	if (APlayerController*  PlayerController = GetOwningPlayerController())
	{
		LocalPlayer = PlayerController->GetLocalPlayer();
	}
	
	if (LocalPlayer)
	{
		RemoveOverlayWidget();
		OverlayWidget = UCommonUIExtensions::PushContentToLayer_ForPlayer(LocalPlayer, TAG_UI_LAYER_GAME, OverlayWidgetClass);
	}
}

void AArenaHUD::RemoveOverlayWidget()
{
	if (IsValid(OverlayWidget))
	{
		UCommonUIExtensions::PopContentFromLayer(OverlayWidget);
	}
	OverlayWidget = nullptr;
}

void AArenaHUD::BeginPlay()
{
	Super::BeginPlay();

	APlayerController* Player = GetOwningPlayerController();
	if (Player && Player->GetLocalPlayer())
	{
		if (UClass* HintClass = GetDefault<UArenaCombatUISettings>()->HintClass.LoadSynchronous())
		{
			CombatHint = CreateWidget<UArenaCombatHint>(Player, HintClass);
			if (CombatHint)
			{
				SyncCombatHintVisibility();
				CombatHint->StartObserving();
			}
		}
	}
}

void AArenaHUD::SyncCombatHintVisibility() const
{
	if (CombatHint)
	{
		CombatHint->SetHUDVisible(bShowHUD);
	}
}

void AArenaHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (CombatHint)
	{
		CombatHint->StopObserving();
		CombatHint = nullptr;
	}
	RemoveOverlayWidget();
	Super::EndPlay(EndPlayReason);
}
