// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Engine/DataTable.h"
#include "Messaging/CommonGameDialog.h"
#include "Messaging/CommonMessagingSubsystem.h"

#include "ArenaConfirmationScreen.generated.h"

class IWidgetCompilerLog;

class UArenaButtonBase;
class UCommonButtonBase;
class UCommonRotator;
class UCommonTextBlock;
class UCommonRichTextBlock;
class UDynamicEntryBox;
class UCommonBorder;

/** A confirmation with a single choice. The caller reads SelectedIndex on confirmation. */
UCLASS(Transient)
class ARENA_API UArenaChoiceDialogDescriptor : public UCommonGameDialogDescriptor
{
	GENERATED_BODY()

public:
	TArray<FText> Options;
	int32 SelectedIndex = 0;
};

UCLASS(Abstract, BlueprintType, Blueprintable)
class ARENA_API UArenaConfirmationScreen : public UCommonGameDialog
{
	GENERATED_BODY()

public:
	virtual void SetupDialog(UCommonGameDialogDescriptor* Descriptor, FCommonMessagingResultDelegate ResultCallback) override;
	virtual void KillDialog() override;

protected:
	virtual void NativeOnInitialized() override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual void CloseConfirmationWindow(ECommonMessagingResult Result);

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Dialog")
	void BP_OnChoiceAvailabilityChanged(bool bHasChoices);

#if WITH_EDITOR
	virtual void ValidateCompiledDefaults(IWidgetCompilerLog& CompileLog) const override;
#endif

private:

	UFUNCTION()
	FEventReply HandleTapToCloseZoneMouseButtonDown(FGeometry MyGeometry, const FPointerEvent& MouseEvent);

	FCommonMessagingResultDelegate OnResultCallback;

	TWeakObjectPtr<UWidget> DefaultFocusButton;

	TArray<TPair<TWeakObjectPtr<UArenaButtonBase>, ECommonMessagingResult>> ButtonActionBindings;

	bool bHasClosed = false;

private:
	UPROPERTY(Meta = (BindWidget))
	TObjectPtr<UCommonTextBlock> Text_Title;

	UPROPERTY(Meta = (BindWidget))
	TObjectPtr<UCommonRichTextBlock> RichText_Description;

	UPROPERTY(Transient)
	TObjectPtr<UArenaChoiceDialogDescriptor> ChoiceDescriptor;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonRotator> ChoiceRotator;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonButtonBase> PreviousChoice;

	UPROPERTY(meta = (BindWidget))
	TObjectPtr<UCommonButtonBase> NextChoice;

	UPROPERTY(Meta = (BindWidget))
	TObjectPtr<UDynamicEntryBox> EntryBox_Buttons;

	UPROPERTY(Meta = (BindWidget))
	TObjectPtr<UCommonBorder> Border_TapToCloseZone;

	UPROPERTY(EditDefaultsOnly, meta = (RowType = "/Script/CommonUI.CommonInputActionDataBase"))
	FDataTableRowHandle CancelAction;
};
