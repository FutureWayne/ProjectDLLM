// Copyright Ludens Studio. All Rights Reserved.


#include "UI/ArenaHUDLayout.h"

#include "CommonUIExtensions.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Input/CommonUIInputTypes.h"
#include "NativeGameplayTags.h"
#include "UI/ArenaPauseMenuWidget.h"
#include "UITag.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UI_LAYER_MENU, "UI.Layer.Menu");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_UI_ACTION_ESCAPE, "UI.Action.Escape");

UArenaHUDLayout::UArenaHUDLayout(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
}

void UArenaHUDLayout::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	RegisterUIActionBinding(FBindUIActionArgs(FUIActionTag::ConvertChecked(TAG_UI_ACTION_ESCAPE), false, FSimpleDelegate::CreateUObject(this, &ThisClass::HandleEscapeAction)));
}

void UArenaHUDLayout::NativeConstruct()
{
	Super::NativeConstruct();

	if (GetOwningLocalPlayer() && !EscapeMenuClass.IsNull() && !EscapeMenuPreload)
	{
		EscapeMenuPreload = UAssetManager::GetStreamableManager().RequestAsyncLoad(
			EscapeMenuClass.ToSoftObjectPath(), FStreamableDelegate::CreateUObject(this, &ThisClass::PreloadSettingsScreen));
	}
}

void UArenaHUDLayout::NativeDestruct()
{
	if (EscapeMenuPreload)
	{
		EscapeMenuPreload->CancelHandle();
		EscapeMenuPreload.Reset();
	}
	if (SettingsScreenPreload)
	{
		SettingsScreenPreload->CancelHandle();
		SettingsScreenPreload.Reset();
	}

	Super::NativeDestruct();
}

void UArenaHUDLayout::PreloadSettingsScreen()
{
	const UClass* LoadedEscapeMenuClass = EscapeMenuClass.Get();
	const UArenaPauseMenuWidget* PauseMenuDefaults = LoadedEscapeMenuClass
		? Cast<UArenaPauseMenuWidget>(LoadedEscapeMenuClass->GetDefaultObject()) : nullptr;
	if (PauseMenuDefaults && !PauseMenuDefaults->GetSettingsScreenClass().IsNull())
	{
		SettingsScreenPreload = UAssetManager::GetStreamableManager().RequestAsyncLoad(
			PauseMenuDefaults->GetSettingsScreenClass().ToSoftObjectPath());
	}
}

void UArenaHUDLayout::HandleEscapeAction()
{
	if (ensure(!EscapeMenuClass.IsNull()))
	{
		UCommonUIExtensions::PushStreamedContentToLayer_ForPlayer(GetOwningLocalPlayer(), TAG_UI_LAYER_MENU, EscapeMenuClass);
	}
}
