// Copyright Epic Games, Inc. All Rights Reserved.

#pragma once

#include "Components/ListView.h"

#include "GameSettingListView.generated.h"

class STableViewBase;

class UGameSetting;
class UGameSettingCollection;
class ULocalPlayer;
class UGameSettingVisualData;

enum class EGameSettingEntrySound : uint8
{
	Hovered,
	Clicked
};

/**
 * List of game settings.  Every entry widget needs to extend from GameSettingListEntryBase.
 */
UCLASS(meta = (EntryClass = GameSettingListEntryBase))
class GAMESETTINGS_API UGameSettingListView : public UListView
{
	GENERATED_BODY()

public:
	UGameSettingListView(const FObjectInitializer& ObjectInitializer);

	void AddNameOverride(const FName& DevName, const FText& OverrideName);
	void PlayEntrySound(UGameSetting* Setting, EGameSettingEntrySound Sound, int32 UserIndex = 0);

#if WITH_EDITOR
	virtual void ValidateCompiledDefaults(IWidgetCompilerLog& InCompileLog) const override;
#endif

protected:
	virtual UUserWidget& OnGenerateEntryWidgetInternal(UObject* Item, TSubclassOf<UUserWidget> DesiredEntryClass, const TSharedRef<STableViewBase>& OwnerTable) override;
	virtual bool OnIsSelectableOrNavigableInternal(UObject* SelectedItem) override;
	virtual void OnItemClickedInternal(UObject* Item) override;

protected:
	UPROPERTY(EditAnywhere)
	TObjectPtr<UGameSettingVisualData> VisualData;

private:
	TMap<FName, FText> NameOverrides;
};
