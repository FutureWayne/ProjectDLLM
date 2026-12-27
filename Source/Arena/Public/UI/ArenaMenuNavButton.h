// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "UI/ArenaButtonBase.h"
#include "ArenaMenuNavButton.generated.h"

/**
 * Business-state base for front-end menu buttons (navigation blades and octagonal action buttons).
 * Holds the semantic metadata, busy lock and focus-path state. Layout, colors, materials, sounds and
 * animations are owned by the Widget Blueprint, which reacts to the BP_On... events below.
 */
UCLASS(Abstract, BlueprintType, Blueprintable)
class ARENA_API UArenaMenuNavButton : public UArenaButtonBase
{
	GENERATED_BODY()

public:
	/** Sets the index label, title, subtitle and destructive flag, then notifies the Blueprint. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void SetNavMetadata(const FText& InIndexLabel, const FText& InTitleText, const FText& InSubtitleText, bool bInIsDestructive);

	/** Locks or unlocks interaction while an asynchronous request is running. The button keeps its size. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Menu")
	void SetBusy(bool bInBusy, const FText& InBusyText);

	/** Sent for an accepted local action or a host start transition, never for a snapshot refresh. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	void BP_OnActionStateChanged();

	UFUNCTION(BlueprintPure, Category = "Arena|Menu")
	const FText& GetIndexLabel() const
	{
		return IndexLabel;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Menu")
	const FText& GetSubtitleText() const
	{
		return SubtitleText;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Menu")
	bool GetIsDestructive() const
	{
		return bIsDestructive;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Menu")
	bool GetIsBusy() const
	{
		return bIsBusy;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Menu")
	bool GetHasFocusPath() const
	{
		return bHasFocusPath;
	}

	UFUNCTION(BlueprintPure, Category = "Arena|Menu")
	const FText& GetBusyDisplayText() const
	{
		return BusyText;
	}

protected:
	// UUserWidget interface
	virtual void NativePreConstruct() override;
	virtual void NativeOnAddedToFocusPath(const FFocusEvent& InFocusEvent) override;
	virtual void NativeOnRemovedFromFocusPath(const FFocusEvent& InFocusEvent) override;
	// End of UUserWidget interface

	// UCommonButtonBase interface
	virtual void NativeOnHovered() override;
	virtual void NativeOnUnhovered() override;
	virtual void OnInputMethodChanged(ECommonInputType CurrentInputType) override;
	// End of UCommonButtonBase interface

	/** Metadata changed. The Blueprint refreshes its texts and the destructive accent. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	void BP_OnNavMetadataUpdated(const FText& InIndexLabel, const FText& InSubtitleText, bool bInIsDestructive);

	/** Busy state changed, including the initial snapshot emitted from PreConstruct. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	void BP_OnBusyStateChanged(bool bInIsBusy, const FText& InBusyDisplayText);

	/** Keyboard or gamepad focus entered or left this button's focus path. */
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Menu")
	void BP_OnFocusPathChanged(bool bInHasFocusPath);

private:
	bool IsUsingGamepad() const;
	void SetFocusPathVisualState(bool bInHasFocusPath);
	UPROPERTY(EditAnywhere, Category = "Arena|Menu")
	FText IndexLabel;

	UPROPERTY(EditAnywhere, Category = "Arena|Menu")
	FText SubtitleText;

	UPROPERTY(EditAnywhere, Category = "Arena|Menu")
	bool bIsDestructive = false;

	UPROPERTY(EditAnywhere, Category = "Arena|Menu")
	FText BusyText;

	bool bIsBusy = false;

	bool bHasFocusPath = false;
};
