// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaRoomChatWidget.h"

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "CommonInputSubsystem.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Engine/Console.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GameFramework/PlayerController.h"
#include "GameState/ArenaLobbyGameState.h"
#include "Input/CommonUIActionRouterBase.h"
#include "InputCoreTypes.h"
#include "LoadingScreenManager.h"
#include "NativeGameplayTags.h"
#include "Player/ArenaPlayerState.h"
#include "PrimaryGameLayout.h"
#include "System/ArenaRoomChatSubsystem.h"
#include "UI/ArenaHUDLayout.h"
#include "UI/ArenaLobbyWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Widgets/SViewport.h"

#define LOCTEXT_NAMESPACE "ArenaRoomChat"

namespace ArenaRoomChat
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MenuLayer, "UI.Layer.Menu");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(GameMenuLayer, "UI.Layer.GameMenu");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ModalLayer, "UI.Layer.Modal");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ScoreboardInput, "InputTag.ShowScoreboard");

	constexpr int32 PreviewCount = 4;

	// Keyboard accept can otherwise activate the focused lobby button before the viewport sees it.
	class FChatInputProcessor final : public IInputProcessor
	{
	public:
		explicit FChatInputProcessor(UArenaRoomChatWidget* InOwner)
			: Owner(InOwner)
		{
		}

		virtual void Tick(float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
		{
			// Focus, console and room readiness can change independently of the CommonUI stacks.
			TimeToNextCheck -= DeltaTime;
			if (TimeToNextCheck <= 0.0f && Owner.IsValid())
			{
				TimeToNextCheck = 0.1f;
				Owner->RefreshAvailability();
			}
		}

		virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& Event) override
		{
			if (Event.GetKey() == EKeys::Enter && Owner.IsValid())
			{
				return Owner->HandleChatKey(Event);
			}
			return false;
		}

	private:
		TWeakObjectPtr<UArenaRoomChatWidget> Owner;
		float TimeToNextCheck = 0.0f;
	};
}

void UArenaRoomChatEntry::SetMessage(const FArenaRoomChatMessage& Message, bool bPreview)
{
	if (Message.Type == EArenaRoomChatMessageType::PlayerJoined)
	{
		ChannelText->SetText(LOCTEXT("System", "[System]"));
		SenderText->SetText(FText::GetEmpty());
		BodyText->SetText(FText::FormatNamed(LOCTEXT("PlayerJoined", "{PlayerName} joined the room."),
			TEXT("PlayerName"), FText::AsCultureInvariant(Message.SenderName)));
		BP_OnMessageSet(INDEX_NONE, false, bPreview);
		return;
	}

	ChannelText->SetText(LOCTEXT("Channel", "[Room]"));
	SenderText->SetText(FText::AsCultureInvariant(Message.SenderName));
	BodyText->SetText(FText::AsCultureInvariant(Message.Body));
	BP_OnMessageSet(Message.TeamId, false, bPreview);
}

void UArenaRoomChatEntry::SetNotice(const FText& Notice)
{
	ChannelText->SetText(LOCTEXT("Channel", "[Room]"));
	SenderText->SetText(FText::GetEmpty());
	BodyText->SetText(Notice);
	BP_OnMessageSet(INDEX_NONE, true, false);
}

void UArenaRoomChatHint::NativeConstruct()
{
	Super::NativeConstruct();

	if (UArenaRoomChatSubsystem* Chat = ULocalPlayer::GetSubsystem<UArenaRoomChatSubsystem>(GetOwningLocalPlayer()))
	{
		Chat->OnShortcutChanged.AddUObject(this, &ThisClass::RefreshShortcut);
	}
	RefreshShortcut();
}

void UArenaRoomChatHint::NativeDestruct()
{
	if (UArenaRoomChatSubsystem* Chat = ULocalPlayer::GetSubsystem<UArenaRoomChatSubsystem>(GetOwningLocalPlayer()))
	{
		Chat->OnShortcutChanged.RemoveAll(this);
	}
	Super::NativeDestruct();
}

void UArenaRoomChatHint::RefreshShortcut()
{
	const UArenaRoomChatSubsystem* Chat = ULocalPlayer::GetSubsystem<UArenaRoomChatSubsystem>(GetOwningLocalPlayer());
	BP_OnShortcutChanged(Chat && Chat->HasChatShortcut());
}

UArenaRoomChatWidget::UArenaRoomChatWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	InputConfig = EArenaWidgetInputMode::Menu;
	bIsModal = true;
	bAutoActivate = false;
	bAutoRestoreFocus = false;
}

void UArenaRoomChatWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();

	MessageInput->OnTextCommitted.AddUniqueDynamic(this, &ThisClass::HandleCommitted);
	MessageInput->SetHintText(LOCTEXT("Hint", "Send a message to the room"));
}

void UArenaRoomChatWidget::NativeConstruct()
{
	Super::NativeConstruct();

	UnbindChat();
	ResetView();
	Chat = ULocalPlayer::GetSubsystem<UArenaRoomChatSubsystem>(GetOwningLocalPlayer());
	if (Chat.IsValid() && FSlateApplication::IsInitialized())
	{
		Chat->OnMessage.AddUObject(this, &ThisClass::HandleMessage);
		Chat->OnRejected.AddUObject(this, &ThisClass::HandleRejection);
		Chat->OnHistoryCleared.AddUObject(this, &ThisClass::ResetView);
		Chat->OnTravel.AddUObject(this, &ThisClass::ResetView);
		if (ULoadingScreenManager* Loading = UGameInstance::GetSubsystem<ULoadingScreenManager>(GetGameInstance()))
		{
			Loading->OnLoadingScreenVisibilityChangedDelegate().AddUObject(this, &ThisClass::HandleLoading);
		}

		InputProcessor = MakeShared<ArenaRoomChat::FChatInputProcessor>(this);
		FSlateApplication::Get().RegisterInputPreProcessor(InputProcessor);
		RefreshAvailability();
	}
}

void UArenaRoomChatWidget::NativeDestruct()
{
	CloseEditor();
	UnbindChat();
	Super::NativeDestruct();
}

void UArenaRoomChatWidget::UnbindChat()
{
	SetShortcutAvailable(false);
	if (InputProcessor && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().UnregisterInputPreProcessor(InputProcessor);
	}
	InputProcessor.Reset();
	if (UArenaRoomChatSubsystem* LocalChat = Chat.Get())
	{
		LocalChat->OnMessage.RemoveAll(this);
		LocalChat->OnRejected.RemoveAll(this);
		LocalChat->OnHistoryCleared.RemoveAll(this);
		LocalChat->OnTravel.RemoveAll(this);
	}
	if (ULoadingScreenManager* Loading = UGameInstance::GetSubsystem<ULoadingScreenManager>(GetGameInstance()))
	{
		Loading->OnLoadingScreenVisibilityChangedDelegate().RemoveAll(this);
	}
	Chat.Reset();
}

bool UArenaRoomChatWidget::IsInLobby() const
{
	const UWorld* World = GetWorld();
	return World && World->GetGameState<AArenaLobbyGameState>();
}

bool UArenaRoomChatWidget::CanOpen() const
{
	const ULocalPlayer* Player = GetOwningLocalPlayer();
	const UGameViewportClient* Viewport = Player ? Player->ViewportClient : nullptr;
	if (!Viewport || !Chat.IsValid() || !Chat->CanChat()
		|| (Viewport->ViewportConsole && !Viewport->ViewportConsole->ConsoleState.IsNone()))
	{
		return false;
	}
	const ULoadingScreenManager* Loading = UGameInstance::GetSubsystem<ULoadingScreenManager>(GetGameInstance());
	if (Loading && Loading->GetLoadingScreenDisplayStatus())
	{
		return false;
	}

	UPrimaryGameLayout* Root = UPrimaryGameLayout::GetPrimaryGameLayout(GetOwningLocalPlayer());
	if (!Root || !Root->IsVisible() || Root->IsDormant())
	{
		return false;
	}
	auto GetTop = [Root](FGameplayTag Tag) -> UCommonActivatableWidget*
	{
		const UCommonActivatableWidgetContainerBase* Stack = Root->GetLayerWidget(Tag);
		return Stack ? Stack->GetActiveWidget() : nullptr;
	};
	if (GetTop(ArenaRoomChat::ModalLayer))
	{
		return false;
	}

	// The held scoreboard shares GameMenu with interactive screens such as loadout.
	// Enter may release the scoreboard, but must leave the other screens in control.
	const UCommonActivatableWidget* GameMenu = GetTop(ArenaRoomChat::GameMenuLayer);
	if (GameMenu)
	{
		const AArenaPlayerState* State = GetOwningPlayerState<AArenaPlayerState>();
		const UArenaAbilitySystemComponent* Abilities = State ? State->GetArenaAbilitySystemComponent() : nullptr;
		if (!Abilities || !Abilities->IsAbilityInputActive(ArenaRoomChat::ScoreboardInput))
		{
			return false;
		}
	}

	const UCommonActivatableWidget* Menu = GetTop(ArenaRoomChat::MenuLayer);
	const UArenaLobbyWidget* Lobby = Cast<UArenaLobbyWidget>(Menu);
	if (IsInLobby() ? (!Lobby || Lobby->IsControlsOverlayOpen() || !Lobby->IsActivated()) : (Menu != nullptr))
	{
		return false;
	}
	if (const UCommonUIActionRouterBase* Router = Player->GetSubsystem<UCommonUIActionRouterBase>())
	{
		const UCommonActivatableWidget* Leaf = Router->GetLeafmostActivatableWidget();
		if (Leaf && Leaf != this && Leaf != Lobby && Leaf != GameMenu && !Leaf->IsA<UArenaHUDLayout>())
		{
			return false;
		}
	}
	return true;
}

void UArenaRoomChatWidget::SetShortcutAvailable(bool bAvailable)
{
	UArenaRoomChatSubsystem* LocalChat = Chat.Get();
	if (LocalChat && (LocalChat->ShortcutTarget.Get() == this) != bAvailable)
	{
		LocalChat->ShortcutTarget = bAvailable ? this : nullptr;
		LocalChat->OnShortcutChanged.Broadcast();
	}
}

void UArenaRoomChatWidget::RefreshAvailability()
{
	const bool bCanOpen = !IsActivated() && CanOpen();
	const UCommonInputSubsystem* Input = bCanOpen ? UCommonInputSubsystem::Get(GetOwningLocalPlayer()) : nullptr;
	SetShortcutAvailable(bCanOpen && (!Input || Input->GetCurrentInputType() == ECommonInputType::MouseAndKeyboard));
	if (!bCanOpen || Chat->PendingPreviewCount == 0)
	{
		return;
	}

	const TArray<FArenaRoomChatMessage>& Messages = Chat->GetHistory();
	const int32 Count = FMath::Min(ArenaRoomChat::PreviewCount, Chat->PendingPreviewCount);
	Chat->PendingPreviewCount = 0;
	for (int32 Index = Messages.Num() - Count; Index < Messages.Num(); ++Index)
	{
		AddEntry(&Messages[Index]);
	}
}

bool UArenaRoomChatWidget::HandleChatKey(const FKeyEvent& KeyEvent)
{
	if (KeyEvent.GetKey() != EKeys::Enter || KeyEvent.IsAltDown()
		|| KeyEvent.IsControlDown() || KeyEvent.IsCommandDown() || KeyEvent.IsShiftDown()
		|| IsActivated() || !Chat.IsValid() || Chat->IsEditing())
	{
		return false;
	}

	const ULocalPlayer* Player = GetOwningLocalPlayer();
	const UGameViewportClient* Viewport = Player ? Player->ViewportClient : nullptr;
	if (!Viewport)
	{
		return false;
	}

	// A Slate processor is shared by all PIE windows. Never intercept another user's input.
	const TSharedPtr<const FSlateUser> User = Player->GetSlateUser();
	const TSharedPtr<SViewport> Surface = Viewport->GetGameViewportWidget();
	const int32 UserIndex = KeyEvent.GetUserIndex();
	if (!User || User->GetUserIndex() != UserIndex || !Surface
		|| (!Surface->HasUserFocus(UserIndex).IsSet() && !Surface->HasUserFocusedDescendants(UserIndex)))
	{
		return false;
	}

	return KeyEvent.IsRepeat() ? CanOpen() : TryOpen();
}

bool UArenaRoomChatWidget::TryOpen()
{
	if (IsActivated() || !CanOpen() || Chat->IsEditing())
	{
		return false;
	}
	const TSharedPtr<const FSlateUser> User = GetOwningLocalPlayer()->GetSlateUser();
	if (!User)
	{
		return false;
	}
	PreviousFocus = User->GetFocusedWidget();
	ActivateWidget();
	return true;
}

void UArenaRoomChatWidget::NativeOnActivated()
{
	if (UArenaRoomChatSubsystem* LocalChat = Chat.Get())
	{
		LocalChat->Editor = this;
		LocalChat->PendingPreviewCount = 0;
		SetShortcutAvailable(false);
		if (APlayerController* Controller = GetOwningPlayer())
		{
			Controller->FlushPressedKeys();
		}
		BP_OnEditingChanged(true, IsInLobby());
		PreviewEntries->ClearChildren();
		ChatHistory->ClearChildren();
		for (const FArenaRoomChatMessage& Message : LocalChat->GetHistory())
		{
			AddEntry(&Message);
		}
		ChatHistory->ScrollToEnd();
	}
	Super::NativeOnActivated();
	if (IsActivated() && GetOwningPlayer() && !MessageInput->HasUserFocusedDescendants(GetOwningPlayer()))
	{
		MessageInput->SetUserFocus(GetOwningPlayer());
	}
}

void UArenaRoomChatWidget::NativeOnDeactivated()
{
	if (Chat.IsValid() && Chat->Editor.Get() == this)
	{
		Chat->Editor.Reset();
	}
	MessageInput->SetText(FText::GetEmpty());
	ChatHistory->ClearChildren();
	BP_OnEditingChanged(false, IsInLobby());
	Super::NativeOnDeactivated();
	RefreshAvailability();
}

UWidget* UArenaRoomChatWidget::NativeGetDesiredFocusTarget() const
{
	return MessageInput;
}

void UArenaRoomChatWidget::CloseEditor(bool bRestoreFocus)
{
	if (!IsActivated())
	{
		return;
	}

	const TSharedPtr<SWidget> Target = PreviousFocus.Pin();
	PreviousFocus.Reset();
	DeactivateWidget();

	// CommonUI can take a frame to pick the next root. Return explicit submissions and
	// cancellations to the originating viewport or lobby button immediately.
	if (bRestoreFocus && Target && GetOwningLocalPlayer())
	{
		if (const TSharedPtr<FSlateUser> User = GetOwningLocalPlayer()->GetSlateUser())
		{
			FSlateApplication::Get().SetUserFocus(User->GetUserIndex(), Target, EFocusCause::SetDirectly);
		}
	}
}

FReply UArenaRoomChatWidget::NativeOnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& KeyEvent)
{
	if (IsActivated())
	{
		const FKey Key = KeyEvent.GetKey();
		if (Key == EKeys::Escape || Key == EKeys::Virtual_Gamepad_Back.GetVirtualKey())
		{
			CloseEditor(true);
			return FReply::Handled();
		}
		if (Key == EKeys::Tab || (Key == EKeys::Enter && KeyEvent.IsRepeat()))
		{
			return FReply::Handled();
		}
	}
	return Super::NativeOnPreviewKeyDown(Geometry, KeyEvent);
}

FReply UArenaRoomChatWidget::NativeOnMouseButtonDown(const FGeometry& Geometry, const FPointerEvent& MouseEvent)
{
	if (IsActivated())
	{
		CloseEditor(true);
		return FReply::Handled();
	}
	return Super::NativeOnMouseButtonDown(Geometry, MouseEvent);
}

void UArenaRoomChatWidget::HandleCommitted(const FText& Text, ETextCommit::Type Method)
{
	if (!IsActivated())
	{
		return;
	}

	// IME composition and focus changes are not submissions. Close before the synchronous host echo.
	FString Body = Text.ToString();
	CloseEditor(Method == ETextCommit::OnEnter);
	if (Method == ETextCommit::OnEnter && Chat.IsValid())
	{
		HandleRejection(Chat->Submit(MoveTemp(Body)));
	}
}

void UArenaRoomChatWidget::HandleMessage(const FArenaRoomChatMessage& Message)
{
	if (IsActivated() && Chat.IsValid())
	{
		Chat->PendingPreviewCount = 0;
		AddEntry(&Message);
	}
	else
	{
		RefreshAvailability();
	}
}

void UArenaRoomChatWidget::HandleRejection(EArenaRoomChatResult Reason)
{
	switch (Reason)
	{
	case EArenaRoomChatResult::TooLong:
		AddEntry(nullptr, FText::Format(LOCTEXT("TooLong", "Messages can contain up to {0} characters."), FText::AsNumber(FArenaRoomChatRules::MaxCharacters)));
		break;
	case EArenaRoomChatResult::InvalidText:
		AddEntry(nullptr, LOCTEXT("InvalidText", "Remove line breaks and control characters."));
		break;
	case EArenaRoomChatResult::RateLimited:
		AddEntry(nullptr, LOCTEXT("RateLimited", "You're sending messages too quickly. Try again in a moment."));
		break;
	case EArenaRoomChatResult::Unavailable:
		AddEntry(nullptr, LOCTEXT("Unavailable", "Room chat is unavailable."));
		break;
	default:
		break;
	}
}

void UArenaRoomChatWidget::AddEntry(const FArenaRoomChatMessage* Message, const FText& Notice)
{
	if (!EntryClass)
	{
		return;
	}

	const bool bHistory = IsActivated();
	UPanelWidget* List = bHistory ? static_cast<UPanelWidget*>(ChatHistory) : static_cast<UPanelWidget*>(PreviewEntries);
	const int32 Limit = bHistory ? UArenaRoomChatSubsystem::MaxHistory : ArenaRoomChat::PreviewCount;
	const bool bAtEnd = bHistory && ChatHistory->GetScrollOffset() >= ChatHistory->GetScrollOffsetOfEnd() - KINDA_SMALL_NUMBER;
	if (List->GetChildrenCount() >= Limit)
	{
		List->RemoveChildAt(0);
	}
	UArenaRoomChatEntry* Entry = CreateWidget<UArenaRoomChatEntry>(GetOwningPlayer(), EntryClass);
	if (!Entry)
	{
		return;
	}
	List->AddChild(Entry);
	if (Message)
	{
		Entry->SetMessage(*Message, !bHistory);
	}
	else
	{
		Entry->SetNotice(Notice);
	}
	if (!bHistory)
	{
		BP_OnPreview(IsInLobby());
	}
	else if (bAtEnd)
	{
		ChatHistory->ScrollToEnd();
	}
}

void UArenaRoomChatWidget::HandleLoading(bool bLoading)
{
	if (bLoading)
	{
		ResetView();
	}
	else
	{
		RefreshAvailability();
	}
}

void UArenaRoomChatWidget::ResetView()
{
	CloseEditor();
	SetShortcutAvailable(false);
	PreviewEntries->ClearChildren();
	ChatHistory->ClearChildren();
	BP_OnEditingChanged(false, IsInLobby());
}

#undef LOCTEXT_NAMESPACE
