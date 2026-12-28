// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Messages/ArenaRoomChat.h"
#include "UI/ArenaActivatableWidget.h"
#include "ArenaRoomChatWidget.generated.h"

class IInputProcessor;
class UArenaRoomChatSubsystem;
class UEditableTextBox;
class UScrollBox;
class UTextBlock;
class UVerticalBox;

namespace ArenaRoomChat
{
	class FChatInputProcessor;
}

UCLASS(Abstract)
class ARENA_API UArenaRoomChatEntry : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetMessage(const FArenaRoomChatMessage& Message, bool bPreview);
	void SetNotice(const FText& Notice);

protected:
	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Chat")
	void BP_OnMessageSet(int32 TeamId, bool bNotice, bool bPreview);

private:
	UPROPERTY(BlueprintReadOnly, Category = "Arena|Chat", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> ChannelText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Chat", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> SenderText;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Chat", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UTextBlock> BodyText;
};

/** The combat HUD and the finale each supply their own key hint presentation. */
UCLASS(Abstract)
class ARENA_API UArenaRoomChatHint : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Chat")
	void BP_OnShortcutChanged(bool bAvailable);

private:
	void RefreshShortcut();
};

/** Lives alongside the CommonUI stacks. Only takes activation focus while composing. */
UCLASS(Abstract)
class ARENA_API UArenaRoomChatWidget : public UArenaActivatableWidget
{
	GENERATED_BODY()

public:
	explicit UArenaRoomChatWidget(const FObjectInitializer& ObjectInitializer);

	bool HandleChatKey(const FKeyEvent& KeyEvent);
	bool TryOpen();

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeOnActivated() override;
	virtual void NativeOnDeactivated() override;
	virtual UWidget* NativeGetDesiredFocusTarget() const override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent) override;
	virtual FReply NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override;

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Chat")
	void BP_OnEditingChanged(bool bEditing, bool bInLobby);

	UFUNCTION(BlueprintImplementableEvent, Category = "Arena|Chat")
	void BP_OnPreview(bool bInLobby);

private:
	friend class ArenaRoomChat::FChatInputProcessor;

	UFUNCTION()
	void HandleCommitted(const FText& Text, ETextCommit::Type Method);

	void HandleMessage(const FArenaRoomChatMessage& Message);
	void HandleRejection(EArenaRoomChatResult Reason);
	void HandleLoading(bool bLoading);
	void ResetView();
	void UnbindChat();
	bool IsInLobby() const;
	bool CanOpen() const;
	void RefreshAvailability();
	void SetShortcutAvailable(bool bAvailable);
	void CloseEditor(bool bRestoreFocus = false);
	void AddEntry(const FArenaRoomChatMessage* Message, const FText& Notice = FText::GetEmpty());

	UPROPERTY(EditDefaultsOnly, Category = "Arena|Chat")
	TSubclassOf<UArenaRoomChatEntry> EntryClass;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Chat", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UEditableTextBox> MessageInput;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Chat", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UScrollBox> ChatHistory;

	UPROPERTY(BlueprintReadOnly, Category = "Arena|Chat", meta = (BindWidget, AllowPrivateAccess = "true"))
	TObjectPtr<UVerticalBox> PreviewEntries;

	TWeakObjectPtr<UArenaRoomChatSubsystem> Chat;
	TWeakPtr<SWidget> PreviousFocus;
	TSharedPtr<IInputProcessor> InputProcessor;
};
