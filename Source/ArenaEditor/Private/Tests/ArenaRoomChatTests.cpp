// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/ArenaHealthSet.h"
#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "Blueprint/WidgetBlueprintLibrary.h"
#include "Camera/ArenaPlayerCameraManager.h"
#include "Character/ArenaHealthComponent.h"
#include "CommonActivatableWidget.h"
#include "CommonInputSubsystem.h"
#include "CommonUIExtensions.h"
#include "Components/EditableTextBox.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/WidgetSwitcher.h"
#include "Development/ArenaDeveloperSettings.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Player.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "GameplayEffect.h"
#include "GameMode/ArenaGameMode.h"
#include "GameMode/ArenaLobbyGameMode.h"
#include "GameState/ArenaGameState.h"
#include "GameState/ArenaLobbyGameState.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Input/CommonBoundActionBar.h"
#include "InputActionValue.h"
#include "InputCoreTypes.h"
#include "Internationalization/TextLocalizationManager.h"
#include "Kismet/GameplayStatics.h"
#include "LoadingScreenManager.h"
#include "Messages/ArenaRoomChat.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDeviceNull.h"
#include "Misc/ScopeExit.h"
#include "PlayInEditorDataTypes.h"
#include "Player/ArenaPlayerController.h"
#include "Player/ArenaPlayerState.h"
#include "PrimaryGameLayout.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "System/ArenaRoomChatSubsystem.h"
#include "System/ArenaSystemStatics.h"
#include "Tests/AutomationEditorCommon.h"
#include "UI/ArenaBoundActionButton.h"
#include "UI/ArenaHUDLayout.h"
#include "UI/ArenaLobbyWidget.h"
#include "UI/ArenaPauseMenuWidget.h"
#include "UI/ArenaRoomChatWidget.h"
#include "UI/Widget/ArenaMatchFinaleWidget.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Widgets/SViewport.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaChatRulesTest, "Arena.Chat.Rules",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaChatRulesTest::RunTest(const FString& Parameters)
{
	using EResult = EArenaRoomChatResult;

	FString Body = TEXT("  hello 世界 <b>  ");
	TestEqual(TEXT("Plain text"), FArenaRoomChatRules::Validate(Body), EResult::Accepted);
	TestEqual(TEXT("Whitespace trimmed, markup literal"), Body, FString(TEXT("hello 世界 <b>")));
	Body = TEXT("  \t \u200b ");
	TestEqual(TEXT("Empty text"), FArenaRoomChatRules::Validate(Body), EResult::Empty);
	Body = TEXT("a\nb");
	TestEqual(TEXT("No multiline impersonation"), FArenaRoomChatRules::Validate(Body), EResult::InvalidText);
	Body = TEXT("a\u202eb");
	TestEqual(TEXT("No directional overrides"), FArenaRoomChatRules::Validate(Body), EResult::InvalidText);
	Body = FString::ChrN(200, TEXT('界'));
	TestEqual(TEXT("200 Chinese characters"), FArenaRoomChatRules::Validate(Body), EResult::Accepted);
	Body += TEXT("a");
	TestEqual(TEXT("201 characters"), FArenaRoomChatRules::Validate(Body), EResult::TooLong);
	Body = FString::ChrN(199, TEXT('a')) + TEXT("\U0001f600");
	TestEqual(TEXT("Supplementary character counts once"), FArenaRoomChatRules::Validate(Body), EResult::Accepted);
	Body.AppendChar(static_cast<TCHAR>(0xd800));
	TestEqual(TEXT("Incomplete surrogate"), FArenaRoomChatRules::Validate(Body), EResult::InvalidText);

	FArenaRoomChatRules First;
	FArenaRoomChatRules Second;
	Body = TEXT("hi");
	for (int32 Index = 0; Index < 4; ++Index)
	{
		TestEqual(TEXT("Four messages allowed"), First.Accept(Body, Index), EResult::Accepted);
	}
	TestEqual(TEXT("Fifth within window"), First.Accept(Body, 4.999), EResult::RateLimited);
	TestEqual(TEXT("Independent sender"), Second.Accept(Body, 4.999), EResult::Accepted);
	TestEqual(TEXT("Oldest expires at five seconds"), First.Accept(Body, 5.0), EResult::Accepted);
	TestEqual(TEXT("Rolling window"), First.Accept(Body, 5.1), EResult::RateLimited);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaChatMembershipTest, "Arena.Chat.Membership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaChatMembershipTest::RunTest(const FString& Parameters)
{
	TArray<UGameInstance*> Instances;
	ON_SCOPE_EXIT
	{
		for (UGameInstance* Instance : Instances)
		{
			UWorld* World = Instance->GetWorld();
			World->EndPlay(EEndPlayReason::Destroyed);
			Instance->Shutdown();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};
	auto CreateRoom = [&Instances]()
	{
		UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
		Instances.Add(Instance);
		Instance->InitializeStandalone();
		UWorld* World = Instance->GetWorld();
		const FURL URL(nullptr, TEXT("/Engine/Maps/Entry?game=/Script/Arena.ArenaGameMode"), TRAVEL_Absolute);
		World->SetGameMode(URL);
		World->InitializeActorsForPlay(URL);
		World->BeginPlay();
		return World->GetAuthGameMode<AArenaGameMode>();
	};
	AArenaGameMode* First = CreateRoom();
	AArenaGameMode* Second = CreateRoom();
	if (!TestNotNull(TEXT("First match"), First) || !TestNotNull(TEXT("Second match"), Second))
	{
		return false;
	}
	auto Join = [](AArenaGameMode* Mode, bool bLocal = false, bool bBot = false, bool bSpectator = false)
	{
		APlayerController* Controller = Mode->GetWorld()->SpawnActor<APlayerController>();
		if (!Controller)
		{
			return static_cast<AArenaPlayerState*>(nullptr);
		}
		if (bLocal)
		{
			ULocalPlayer* Local = NewObject<ULocalPlayer>(GEngine);
			Mode->GetGameInstance()->AddLocalPlayer(Local, FPlatformUserId::CreateFromInternalId(0));
			Controller->SetPlayer(Local);
		}
		else
		{
			Controller->Player = NewObject<UPlayer>(Controller);
		}

		AArenaPlayerState* Member = Controller->GetPlayerState<AArenaPlayerState>();
		if (!Member)
		{
			return Member;
		}
		Member->SetIsABot(bBot);
		Member->SetIsOnlyASpectator(bSpectator);
		if (bLocal)
		{
			Member->SetPlayerName(TEXT("Local host"));
			Mode->PostLogin(Controller);
		}
		else
		{
			Mode->GenericPlayerInitialization(Controller);
		}
		return Member;
	};
	AArenaPlayerState* Host = Join(First, true);
	AArenaPlayerState* OtherHost = Join(Second, true);
	if (!TestNotNull(TEXT("First host"), Host) || !TestNotNull(TEXT("Second host"), OtherHost))
	{
		return false;
	}
	UArenaRoomChatSubsystem* Chat = Host->GetPlayerController()->GetLocalPlayer()->GetSubsystem<UArenaRoomChatSubsystem>();
	UArenaRoomChatSubsystem* Other = OtherHost->GetPlayerController()->GetLocalPlayer()->GetSubsystem<UArenaRoomChatSubsystem>();
	if (!TestNotNull(TEXT("First local channel"), Chat) || !TestNotNull(TEXT("Second local channel"), Other))
	{
		return false;
	}
	TestTrue(TEXT("Direct match login announces the local player"), Chat->GetHistory().Num() == 1
		&& Chat->GetHistory()[0].Type == EArenaRoomChatMessageType::PlayerJoined
		&& Chat->GetHistory()[0].SenderName == TEXT("Local host"));
	First->GenericPlayerInitialization(Host->GetPlayerController());
	TestEqual(TEXT("Reinitializing a player does not announce another join"), Chat->GetHistory().Num(), 1);
	TestEqual(TEXT("Submit in first room"), Chat->Submit(TEXT("first room")), EArenaRoomChatResult::Accepted);
	TestEqual(TEXT("Local host receives its own echo"), Chat->GetHistory().Num(), 2);
	TestEqual(TEXT("Second room only sees its own login"), Other->GetHistory().Num(), 1);
	auto CheckAccess = [this](const TCHAR* Label, const AArenaPlayerState* Member, bool bExpected)
	{
		if (TestNotNull(TEXT("Spawned member"), Member))
		{
			TestEqual(Label, Member->CanUseRoomChat(), bExpected);
		}
	};
	CheckAccess(TEXT("Bots are excluded"), Join(First, false, true), false);
	CheckAccess(TEXT("Spectators are excluded"), Join(First, false, false, true), false);
	for (int32 Index = 0; Index < 5; ++Index)
	{
		CheckAccess(TEXT("Five additional players may join"), Join(First), true);
	}
	CheckAccess(TEXT("Seventh player cannot use room chat"), Join(First), false);
	First->Logout(Host->GetPlayerController());
	TestFalse(TEXT("Logged-out host is no longer eligible"), Host->CanUseRoomChat());
	CheckAccess(TEXT("A later admission can use the vacant slot"), Join(First), true);
	return true;
}

namespace ArenaChatTests
{
	constexpr int32 ServerPort = 18697;

	struct FPeer
	{
		UWorld* World = nullptr;
		APlayerController* Controller = nullptr;
		AArenaPlayerState* State = nullptr;
		UArenaRoomChatSubsystem* Chat = nullptr;
		UArenaRoomChatWidget* View = nullptr;
		UArenaLobbyWidget* Lobby = nullptr;

		bool Resolve(UWorld* InWorld)
		{
			World = InWorld;
			Controller = World->GetGameInstance()->GetFirstLocalPlayerController();
			ULocalPlayer* Player = Controller ? Controller->GetLocalPlayer() : nullptr;
			Chat = ULocalPlayer::GetSubsystem<UArenaRoomChatSubsystem>(Player);
			UPrimaryGameLayout* Root = Player ? UPrimaryGameLayout::GetPrimaryGameLayout(Player) : nullptr;
			if (!Chat || !Root || !Chat->CanChat())
			{
				return false;
			}
			State = Controller->GetPlayerState<AArenaPlayerState>();
			View = Cast<UArenaRoomChatWidget>(Root->GetWidgetFromName(TEXT("RoomChat")));
			Lobby = Cast<UArenaLobbyWidget>(GetLayer(TEXT("UI.Layer.Menu")));
			const ULoadingScreenManager* Loading = World->GetGameInstance()->GetSubsystem<ULoadingScreenManager>();
			return State && View && Input() && History() && Preview() && (!Loading || !Loading->GetLoadingScreenDisplayStatus());
		}

		void Press(const FKey& Key) const
		{
			const int32 User = Controller->GetLocalPlayer()->GetSlateUser()->GetUserIndex();
			const FKeyEvent Event(Key, FModifierKeysState(), User, false, 0, 0);
			FSlateApplication::Get().ProcessKeyDownEvent(Event);
			FSlateApplication::Get().ProcessKeyUpEvent(Event);
		}

		UCommonActivatableWidget* GetLayer(const TCHAR* Tag) const
		{
			UPrimaryGameLayout* Root = UPrimaryGameLayout::GetPrimaryGameLayout(Controller->GetLocalPlayer());
			const UCommonActivatableWidgetContainerBase* Layer = Root->GetLayerWidget(FGameplayTag::RequestGameplayTag(Tag));
			return Layer ? Layer->GetActiveWidget() : nullptr;
		}

		UEditableTextBox* Input() const
		{
			return Cast<UEditableTextBox>(View->GetWidgetFromName(TEXT("MessageInput")));
		}

		UScrollBox* History() const
		{
			return Cast<UScrollBox>(View->GetWidgetFromName(TEXT("ChatHistory")));
		}

		UVerticalBox* Preview() const
		{
			return Cast<UVerticalBox>(View->GetWidgetFromName(TEXT("PreviewEntries")));
		}

		void FocusViewport() const
		{
			const ULocalPlayer* Player = Controller->GetLocalPlayer();
			FSlateApplication::Get().SetUserFocus(Player->GetSlateUser()->GetUserIndex(),
				Player->ViewportClient->GetGameViewportWidget(), EFocusCause::SetDirectly);
		}

		AArenaPlayerState* FindMember(const FPeer& Peer) const
		{
			for (APlayerState* Player : World->GetGameState()->PlayerArray)
			{
				if (Player && Player->GetPlayerId() == Peer.State->GetPlayerId())
				{
					return Cast<AArenaPlayerState>(Player);
				}
			}
			return nullptr;
		}

		bool IsPressed(FGameplayTag Input) const
		{
			const UArenaAbilitySystemComponent* Abilities = State->GetArenaAbilitySystemComponent();
			return Abilities->GetActivatableAbilities().ContainsByPredicate([Input](const FGameplayAbilitySpec& Spec)
			{
				return Spec.InputPressed && Spec.GetDynamicSpecSourceTags().HasTagExact(Input);
			});
		}

		UArenaBoundActionButton* LobbyShortcut() const
		{
			const UCommonBoundActionBar* Bar = Lobby ? Lobby->ResolveCommonBoundActionBar() : nullptr;
			if (Bar)
			{
				for (UUserWidget* Entry : Bar->GetAllEntries())
				{
					UArenaBoundActionButton* Button = Cast<UArenaBoundActionButton>(Entry);
					if (Button && Button->GetRepresentedActionName() == TEXT("RoomChat"))
					{
						return Button;
					}
				}
			}
			return nullptr;
		}

		const UUserWidget* Finale() const
		{
			TArray<UUserWidget*> Results;
			UWidgetBlueprintLibrary::GetAllWidgetsOfClass(World, Results, UArenaMatchFinaleWidget::StaticClass(), true);
			return Results.Num() == 1 ? Results[0] : nullptr;
		}

		int32 ReportPage() const
		{
			const UUserWidget* Screen = Finale();
			const UWidgetSwitcher* Pages = Screen ? Cast<UWidgetSwitcher>(Screen->GetWidgetFromName(TEXT("ReportPages"))) : nullptr;
			return Pages ? Pages->GetActiveWidgetIndex() : INDEX_NONE;
		}

		const UArenaRoomChatHint* MatchShortcut(bool bFinale = false) const
		{
			const UUserWidget* Hints = nullptr;
			if (bFinale)
			{
				Hints = Finale();
			}
			else if (const UArenaHUDLayout* HUD = Cast<UArenaHUDLayout>(GetLayer(TEXT("UI.Layer.Game"))))
			{
				Hints = Cast<UUserWidget>(HUD->GetWidgetFromName(TEXT("W_Hint")));
			}
			return Hints ? Cast<UArenaRoomChatHint>(Hints->GetWidgetFromName(TEXT("RoomChatHint"))) : nullptr;
		}

		bool ShowsShortcut(bool bFinale = false) const
		{
			if (Lobby)
			{
				return LobbyShortcut() != nullptr;
			}
			const UArenaRoomChatHint* Hint = MatchShortcut(bFinale);
			return Hint && Hint->IsVisible();
		}

		int32 JoinCount() const
		{
			int32 Count = 0;
			for (const FArenaRoomChatMessage& Item : Chat->GetHistory())
			{
				if (Item.Type == EArenaRoomChatMessageType::PlayerJoined)
				{
					++Count;
				}
			}
			return Count;
		}

		bool HasMessage(const FString& Body) const
		{
			return Chat->GetHistory().ContainsByPredicate([&Body](const FArenaRoomChatMessage& Item)
			{
				return Item.Type == EArenaRoomChatMessageType::Text && Item.Body == Body;
			});
		}

		bool Capture(const TCHAR* Name) const
		{
			if (!FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("ArenaChatScreens")))
			{
				return true;
			}
			TArray<FColor> Pixels;
			FIntVector Size;
			if (!FSlateApplication::Get().TakeScreenshot(Controller->GetLocalPlayer()->ViewportClient->GetGameViewportWidget().ToSharedRef(), Pixels, Size)
				|| Size.X < 1 || Size.Y < 1 || Pixels.Num() != Size.X * Size.Y)
			{
				return false;
			}
			for (FColor& Pixel : Pixels)
			{
				Pixel.A = 255;
			}
			TArray64<uint8> Image;
			FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, Image);
			const FString Dir = FPaths::ProjectSavedDir() / TEXT("Automation/RoomChat");
			IFileManager::Get().MakeDirectory(*Dir, true);
			return FFileHelper::SaveArrayToFile(Image, *(Dir / FString(Name) + TEXT(".png")));
		}
	};

	bool ResolvePeers(TArray<FPeer>& Peers, int32 Count)
	{
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* World = Context.World();
			if (Context.WorldType != EWorldType::PIE || !World || !World->HasBegunPlay())
			{
				continue;
			}
			if (!Peers.AddDefaulted_GetRef().Resolve(World))
			{
				return false;
			}
		}
		if (Peers.Num() != Count)
		{
			return false;
		}
		Peers.Sort([](const FPeer& A, const FPeer& B)
		{
			if (A.World->GetNetMode() != B.World->GetNetMode())
			{
				return A.World->GetNetMode() == NM_ListenServer;
			}
			return A.State->GetPlayerId() < B.State->GetPlayerId();
		});
		return true;
	}

	bool RunInLobby(FAutomationTestBase& Test, TFunction<bool()> CheckRoom)
	{
		if (!GEditor || GEditor->PlayWorld)
		{
			Test.AddError(TEXT("Run in an isolated editor without active PIE."));
			return false;
		}
		FAutomationEditorCommonUtils::LoadMap(TEXT("/Game/Maps/Lobby"));
		IConsoleVariable* Seamless = IConsoleManager::Get().FindConsoleVariable(TEXT("net.AllowPIESeamlessTravel"));
		if (!Test.TestNotNull(TEXT("Seamless PIE"), Seamless))
		{
			return false;
		}
		const int32 OriginalSeamless = Seamless->GetInt();
		Seamless->SetWithCurrentPriority(1);
		const bool bOriginalFlow = GetDefault<UArenaDeveloperSettings>()->bTestFullGameFlowInPIE;
		GetMutableDefault<UArenaDeveloperSettings>()->bTestFullGameFlowInPIE = true;
		const TArray<FNetDriverDefinition> OriginalDrivers = GEngine->NetDriverDefinitions;
		FNetDriverDefinition Driver;
		Driver.DefName = NAME_GameNetDriver;
		Driver.DriverClassName = TEXT("/Script/OnlineSubsystemUtils.IpNetDriver");
		Driver.DriverClassNameFallback = Driver.DriverClassName;
		GEngine->NetDriverDefinitions.RemoveAll([](const FNetDriverDefinition& Item) { return Item.DefName == NAME_GameNetDriver; });
		GEngine->NetDriverDefinitions.Add(Driver);

		ULevelEditorPlaySettings* Settings = NewObject<ULevelEditorPlaySettings>();
		Settings->SetPlayNetMode(PIE_ListenServer);
		Settings->SetPlayNumberOfClients(2);
		Settings->SetRunUnderOneProcess(true);
		Settings->SetServerPort(ServerPort);
		FIntPoint Size(1280, 720);
		FParse::Value(FCommandLine::Get(), TEXT("ArenaChatWidth="), Size.X);
		FParse::Value(FCommandLine::Get(), TEXT("ArenaChatHeight="), Size.Y);
		Settings->SetClientWindowSize(Size);
		Settings->NewWindowWidth = Size.X;
		Settings->NewWindowHeight = Size.Y;
		const bool bHadPreview = FTextLocalizationManager::Get().IsGameLocalizationPreviewEnabled();
		// Set short, distinct test names before the production PostLogin announcement.
		const FDelegateHandle NameHandle = FGameModeEvents::OnGameModePostLoginEvent().AddLambda([](AGameModeBase* Mode, APlayerController* Player)
		{
			if (Mode && Mode->GetWorld()->WorldType == EWorldType::PIE && Mode->IsA<AArenaLobbyGameMode>()
				&& Player && Player->PlayerState)
			{
				Player->PlayerState->SetPlayerName(Player->IsLocalController() ? TEXT("Atlas") : TEXT("Nova"));
			}
		});
		FRequestPlaySessionParams Request;
		Request.EditorPlaySettings = Settings;
		Request.bAllowOnlineSubsystem = false;
		GEditor->RequestPlaySession(Request);

		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MoveTemp(CheckRoom)));
		ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
		ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([OriginalDrivers, OriginalSeamless, Seamless, bOriginalFlow, bHadPreview, NameHandle]()
		{
			FGameModeEvents::OnGameModePostLoginEvent().Remove(NameHandle);
			FTextLocalizationManager& Localization = FTextLocalizationManager::Get();
			if (!bHadPreview && Localization.IsGameLocalizationPreviewEnabled())
			{
				Localization.DisableGameLocalizationPreview();
				Localization.WaitForAsyncTasks();
			}
			GEngine->NetDriverDefinitions = OriginalDrivers;
			Seamless->SetWithCurrentPriority(OriginalSeamless);
			GetMutableDefault<UArenaDeveloperSettings>()->bTestFullGameFlowInPIE = bOriginalFlow;
			return true;
		}));
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaChatNetworkTest, "Arena.Chat.Network",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaChatNetworkTest::RunTest(const FString& Parameters)
{
	using namespace ArenaChatTests;

	enum class EStep : uint8
	{
		Join, Open, Submit, Receive, Disconnected, Rejoin, LateJoin, Exchange, Ready, Countdown,
		Travel, Match, Verify, Restart, SendBatch, ReceiveBatch, Finish
	};
	auto CheckRoom = [this, Step = EStep::Join, Until = FPlatformTime::Seconds() + 240.0, Count = 2,
		Rejoining = TWeakObjectPtr<UArenaRoomChatSubsystem>(), NextCheck = 0.0, Round = 0, Batch = 0,
		PreviousWorld = TWeakObjectPtr<UWorld>()]() mutable
	{
		const double Now = FPlatformTime::Seconds();
		if (Now > Until)
		{
			AddError(FString::Printf(TEXT("Room chat timed out at step %d, %d peers, round %d"), static_cast<int32>(Step), Count, Round));
			return true;
		}
		if (Now < NextCheck)
		{
			return false;
		}

		if (Step == EStep::Disconnected)
		{
			if (!TestTrue(TEXT("The local player survives disconnect"), Rejoining.IsValid()))
			{
				return true;
			}
			UWorld* World = Rejoining->GetWorld();
			if (!World || !World->GetMapName().EndsWith(TEXT("Entry")) || !World->HasBegunPlay())
			{
				return false;
			}
			TestTrue(TEXT("Local history cleared on disconnect"), Rejoining->GetHistory().IsEmpty());
			TestFalse(TEXT("No chat outside a room"), Rejoining->CanChat());
			const FString Address = FString::Printf(TEXT("127.0.0.1:%d"), ServerPort);
			GEngine->SetClientTravel(World, *Address, TRAVEL_Absolute);
			Step = EStep::Rejoin;
			return false;
		}

		TArray<FPeer> Peers;
		if (!ResolvePeers(Peers, Count))
		{
			return false;
		}
		FPeer& Host = Peers[0];
		FPeer& Guest = Peers[1];
		const AArenaLobbyGameState* Lobby = Host.World->GetGameState<AArenaLobbyGameState>();

		if (Step == EStep::Travel)
		{
			for (const FPeer& Peer : Peers)
			{
				if (!Peer.World->GetGameState<AArenaGameState>() || !Peer.World->GetMapName().EndsWith(TEXT("PVP_Resize_and_Design")))
				{
					return false;
				}
			}
			if (PreviousWorld.Get() == Host.World)
			{
				return false;
			}
			Step = EStep::Match;
			NextCheck = Now + 1.0;
			return false;
		}
		if (Step == EStep::Match)
		{
			for (int32 Index = 0; Index < Peers.Num(); ++Index)
			{
				const FPeer& Peer = Peers[Index];
				TestEqual(TEXT("Match travel never announces existing players"), Peer.JoinCount(), Index == 0 ? Count + 1 : Count - Index);
				TestTrue(TEXT("Countdown message survives travel"), Peer.HasMessage(TEXT("starting")));
				TestFalse(TEXT("Travel clears composing"), Peer.Chat->IsEditing());
			}
			Guest.Chat->Submit(FString::Printf(TEXT("round %d"), Round));
			Step = EStep::Verify;
			return false;
		}
		if (Step == EStep::Verify)
		{
			const FString Body = FString::Printf(TEXT("round %d"), Round);
			for (const FPeer& Peer : Peers)
			{
				if (!Peer.HasMessage(Body))
				{
					return false;
				}
				TestEqual(TEXT("Same sender after travel"), Peer.Chat->GetHistory().Last().SenderId, Guest.State->GetPlayerId());
				TestEqual(TEXT("One delivery per round"), Peer.Chat->GetHistory().FilterByPredicate([&Body](const FArenaRoomChatMessage& Item)
				{
					return Item.Type == EArenaRoomChatMessageType::Text && Item.Body == Body;
				}).Num(), 1);
			}
			AddInfo(FString::Printf(TEXT("Delivered to six peers in round %d"), Round));
			if (++Round > 3)
			{
				Step = EStep::SendBatch;
				NextCheck = Now + 5.2;
				return false;
			}
			Step = EStep::Restart;
			NextCheck = Now + 0.5;
			return false;
		}
		if (Step == EStep::Restart)
		{
			PreviousWorld = Host.World;
			UArenaSystemStatics::PlayNextGame(Host.World);
			Step = EStep::Travel;
			return false;
		}
		if (Step == EStep::SendBatch)
		{
			// Exercise real delivery beyond the history limit without bypassing the server limiter.
			for (const FPeer& Sender : Peers)
			{
				for (int32 Index = 0; Index < 4; ++Index)
				{
					Sender.Chat->Submit(FString::Printf(TEXT("batch %d player %d #%d"), Batch, Sender.State->GetPlayerId(), Index));
				}
			}
			Step = EStep::ReceiveBatch;
			return false;
		}
		if (Step == EStep::ReceiveBatch)
		{
			for (const FPeer& Peer : Peers)
			{
				for (const FPeer& Sender : Peers)
				{
					for (int32 Index = 0; Index < 4; ++Index)
					{
						if (!Peer.HasMessage(FString::Printf(TEXT("batch %d player %d #%d"), Batch, Sender.State->GetPlayerId(), Index)))
						{
							return false;
						}
					}
				}
			}
			if (++Batch < 5)
			{
				Step = EStep::SendBatch;
				NextCheck = Now + 5.2;
				return false;
			}
			for (const FPeer& Peer : Peers)
			{
				TestEqual(TEXT("Keeps only 100 delivered messages"), Peer.Chat->GetHistory().Num(), 100);
				TestFalse(TEXT("Old messages are evicted"), Peer.HasMessage(TEXT("starting")));
				TestEqual(TEXT("Four most recent messages in preview"), Peer.Preview()->GetChildrenCount(), 4);
			}
			Guest.FocusViewport();
			Guest.Press(EKeys::Enter);
			TestTrue(TEXT("Chat opens in a live match"), Guest.Chat->IsEditing());
			TestEqual(TEXT("Full scrollback is available"), Guest.History()->GetChildrenCount(), 100);
			Guest.Press(EKeys::Escape);
			Step = EStep::Finish;
			NextCheck = Now + 0.5;
			return false;
		}
		if (Step == EStep::Finish)
		{
			return true;
		}
		if (!Lobby || Lobby->GetOccupiedSeatCount() != Count || !Host.Lobby || !Guest.Lobby)
		{
			return false;
		}
		if (Step == EStep::Join)
		{
			Guest.Lobby->GetDesiredFocusTarget()->SetUserFocus(Guest.Controller);
			Step = EStep::Open;
			NextCheck = Now + 0.25;
		}
		else if (Step == EStep::Open)
		{
			if (!TestEqual(TEXT("Host observes both arrivals"), Host.JoinCount(), 2)
				|| !TestEqual(TEXT("New guest only observes their own arrival"), Guest.JoinCount(), 1))
			{
				return true;
			}
			for (const FPeer& Peer : Peers)
			{
				const FArenaRoomChatMessage& Join = Peer.Chat->GetHistory().Last();
				TestEqual(TEXT("System type"), Join.Type, EArenaRoomChatMessageType::PlayerJoined);
				TestTrue(TEXT("Join is structured, without pre-translated chat text"), Join.Body.IsEmpty());
				TestEqual(TEXT("Arrival has server name"), Join.SenderName, Guest.State->GetPlayerName());
				TestEqual(TEXT("Arrival has server ID"), Join.SenderId, Guest.State->GetPlayerId());
			}
			Guest.Press(EKeys::Enter);
			if (!TestTrue(TEXT("Enter opens chat instead of ready"), Guest.View->IsActivated() && Guest.Chat->IsEditing()))
			{
				return true;
			}
			TestFalse(TEXT("Other PIE window does not capture Enter"), Host.View->IsActivated());
			Step = EStep::Submit;
			NextCheck = Now + 0.25;
		}
		else if (Step == EStep::Submit)
		{
			UEditableTextBox* Input = Guest.Input();
			if (!TestTrue(TEXT("Focused editable text"), Input && (Input->HasAnyUserFocus() || Input->HasFocusedDescendants())))
			{
				return true;
			}
			const FString Typed(TEXT("  hello 世界 <b>  "));
			const int32 User = Guest.Controller->GetLocalPlayer()->GetSlateUser()->GetUserIndex();
			for (TCHAR Character : Typed)
			{
				FSlateApplication::Get().ProcessKeyCharEvent(FCharacterEvent(Character, FModifierKeysState(), User, false));
			}
			if (!TestEqual(TEXT("Slate accepts mixed language input"), Input->GetText().ToString(), Typed))
			{
				return true;
			}
			Guest.Press(EKeys::Enter);
			TestFalse(TEXT("Submit closes the editor"), Guest.Chat->IsEditing());
			Step = EStep::Receive;
		}
		else if (Step == EStep::Receive)
		{
			if (!Host.HasMessage(TEXT("hello 世界 <b>")) || !Guest.HasMessage(TEXT("hello 世界 <b>")))
			{
				return false;
			}
			for (const FPeer& Peer : Peers)
			{
				TestEqual(TEXT("One server echo"), Peer.Chat->GetHistory().Num() - Peer.JoinCount(), 1);
				const FArenaRoomChatMessage& Message = Peer.Chat->GetHistory().Last();
				TestEqual(TEXT("Authoritative name"), Message.SenderName, Guest.State->GetPlayerName());
				TestEqual(TEXT("Authoritative team"), Message.TeamId, Guest.State->GetTeamId());
				TestEqual(TEXT("Plain text preserved"), Message.Body, FString(TEXT("hello 世界 <b>")));
				UVerticalBox* Recent = Peer.Preview();
				if (TestNotNull(TEXT("Real preview list"), Recent))
				{
					TestTrue(TEXT("Real preview includes the latest row"), Recent->GetChildrenCount() >= 1);
				}
			}
			TestFalse(TEXT("Neither Enter activated ready"), Lobby->AreAllPlayersReady());
			Guest.Press(EKeys::Enter);
			TestTrue(TEXT("Enter reopens chat"), Guest.Chat->IsEditing());
			Guest.Press(EKeys::Escape);
			TestFalse(TEXT("Escape closes chat"), Guest.Chat->IsEditing());
			Rejoining = Guest.Chat;
			UGameplayStatics::OpenLevel(Guest.World, TEXT("/Engine/Maps/Entry"));
			Step = EStep::Disconnected;
			NextCheck = Now + 0.75;
		}
		else if (Step == EStep::Rejoin)
		{
			TestTrue(TEXT("Same local player reconnects"), Guest.Chat == Rejoining.Get());
			TestEqual(TEXT("Rejoining receives one new arrival"), Guest.JoinCount(), 1);
			TestEqual(TEXT("No replay on rejoining the room"), Guest.Chat->GetHistory().Num(), 1);
			TestEqual(TEXT("Host sees reconnect once"), Host.JoinCount(), 3);
			TestTrue(TEXT("Host history survives a guest reconnect"), Host.HasMessage(TEXT("hello 世界 <b>")));
			Step = EStep::LateJoin;
		}
		else if (Step == EStep::LateJoin)
		{
			if (Count < 6)
			{
				++Count;
				GEditor->RequestLateJoin();
				return false;
			}
			for (int32 Index = 0; Index < Peers.Num(); ++Index)
			{
				const FPeer& Peer = Peers[Index];
				TestEqual(TEXT("Only arrivals since joining"), Peer.JoinCount(), Index == 0 ? Count + 1 : Count - Index);
				TestEqual(TEXT("No text history for late joins"), Peer.Chat->GetHistory().Num() - Peer.JoinCount(), Index == 0 ? 1 : 0);
				Peer.Chat->Submit(FString::FromInt(Peer.State->GetPlayerId()));
			}
			Step = EStep::Exchange;
		}
		else if (Step == EStep::Exchange)
		{
			for (const FPeer& Peer : Peers)
			{
				for (const FPeer& Sender : Peers)
				{
					if (!Peer.HasMessage(FString::FromInt(Sender.State->GetPlayerId())))
					{
						return false;
					}
				}
			}
			for (int32 Index = 1; Index < Peers.Num(); ++Index)
			{
				Peers[Index].State->RequestLobbyReady(true);
			}
			Step = EStep::Ready;
		}
		else if (Step == EStep::Ready && Lobby->AreAllPlayersReady())
		{
			if (!TestTrue(TEXT("Start via host"), Host.World->GetAuthGameMode<AArenaLobbyGameMode>()->TryStartGame(Host.Controller)))
			{
				return true;
			}
			Host.Chat->Submit(TEXT("starting"));
			Step = EStep::Countdown;
		}
		else if (Step == EStep::Countdown && Guest.HasMessage(TEXT("starting")))
		{
			PreviousWorld = Host.World;
			Step = EStep::Travel;
		}
		return false;
	};
	return RunInLobby(*this, MoveTemp(CheckRoom));
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaChatInteractionTest, "Arena.Chat.Interaction",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaChatInteractionTest::RunTest(const FString& Parameters)
{
	using namespace ArenaChatTests;

	enum class EStep : uint8
	{
		Join, Arrival, Click, Edit, Preview, Faded, Review, Scroll, Controls, Seat, Help, Confirm, Gamepad, Keyboard, Ready, Countdown,
		Travel, InMatch, OpenMatch, Pause, Resume, Playing, Fire, HoldFire, ReleaseFire, ShowScores, Scores, ReleaseScores,
		Eliminate, DeathView, Respawn, Result, Stats, NextMatch, FinaleScores, DismissFinaleScores, Verify, Leave, Disconnect, Clear
	};
	const FGameplayTag PrimaryInput = FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Primary"));
	const FGameplayTag ScoreboardInput = FGameplayTag::RequestGameplayTag(TEXT("InputTag.ShowScoreboard"));
	auto CheckInput = [this, PrimaryInput, ScoreboardInput, Step = EStep::Join, Until = FPlatformTime::Seconds() + 300.0,
		NextCheck = 0.0, OriginalPawn = TWeakObjectPtr<APawn>(), LeavingChat = TWeakObjectPtr<UArenaRoomChatSubsystem>()]() mutable
	{
		const double Now = FPlatformTime::Seconds();
		if (Now > Until)
		{
			AddError(FString::Printf(TEXT("Chat interaction timed out at step %d"), static_cast<int32>(Step)));
			return true;
		}
		if (Now < NextCheck)
		{
			return false;
		}
		if (Step == EStep::Clear)
		{
			if (!TestTrue(TEXT("Local player persists after leaving"), LeavingChat.IsValid()))
			{
				return true;
			}
			if (LeavingChat->CanChat())
			{
				return false;
			}
			TestTrue(TEXT("Leaving the room clears history"), LeavingChat->GetHistory().IsEmpty());
			TestFalse(TEXT("Leaving the room closes chat"), LeavingChat->IsEditing());
			return true;
		}

		TArray<FPeer> Peers;
		if (!ResolvePeers(Peers, 2))
		{
			return false;
		}
		FPeer& Host = Peers[0];
		FPeer& Guest = Peers[1];
		const AArenaLobbyGameState* Lobby = Host.World->GetGameState<AArenaLobbyGameState>();
		const AArenaGameState* Game = Guest.World->GetGameState<AArenaGameState>();
		auto Advance = [&](EStep Stage, double Delay = 0.25)
		{
			Step = Stage;
			Until = FPlatformTime::Seconds() + (Stage == EStep::InMatch || Stage == EStep::Playing ? 150.0 : 45.0);
			NextCheck = FPlatformTime::Seconds() + Delay;
		};
		auto ChatBlocked = [&Guest]()
		{
			const FKeyEvent Key(EKeys::Enter, FModifierKeysState(), Guest.Controller->GetLocalPlayer()->GetSlateUser()->GetUserIndex(), false, 0, 0);
			return !Guest.View->HandleChatKey(Key) && !Guest.Chat->IsEditing();
		};
		auto Send = [this, &Guest](const TCHAR* Body)
		{
			Guest.Press(EKeys::Enter);
			if (!TestTrue(TEXT("Enter opens chat"), Guest.Chat->IsEditing()))
			{
				return false;
			}
			Guest.Input()->SetText(FText::FromString(Body));
			Guest.Press(EKeys::Enter);
			return TestFalse(TEXT("Enter submits and closes"), Guest.Chat->IsEditing());
		};

		switch (Step)
		{
		case EStep::Join:
			if (!Lobby || !Guest.Lobby || !Guest.Lobby->GetLobbySnapshot().bCanUseLobbyAction)
			{
				return false;
			}
			if (FParse::Param(FCommandLine::Get(), TEXT("ArenaChatChinese")))
			{
				FTextLocalizationManager& Localization = FTextLocalizationManager::Get();
				if (!Localization.IsGameLocalizationPreviewEnabled())
				{
					Localization.EnableGameLocalizationPreview(TEXT("zh-Hans"));
					Localization.WaitForAsyncTasks();
				}
				TestEqual(TEXT("Chinese game preview"), Guest.Input()->GetHintText().ToString(), FString(TEXT("向房间里的所有人发送消息")));
			}
			Advance(EStep::Arrival, 0.5);
			break;

		case EStep::Arrival:
		{
			TestTrue(TEXT("Host arrival capture"), Host.Capture(TEXT("Lobby-Joined")));
			TestTrue(TEXT("Guest arrival capture"), Guest.Capture(TEXT("Lobby-MyJoin")));
			TestTrue(TEXT("Closed chat offers Enter in the lobby"), Guest.ShowsShortcut() && Host.ShowsShortcut());
			TestEqual(TEXT("The host sees both arrivals"), Host.JoinCount(), 2);
			if (!TestEqual(TEXT("Local arrival survives initial loading"), Guest.JoinCount(), 1))
			{
				return true;
			}
			TestNull(TEXT("No standalone shortcut on chat"), Guest.View->GetWidgetFromName(TEXT("ChatShortcut")));
			UArenaBoundActionButton* Button = Guest.LobbyShortcut();
			const UTextBlock* Label = Button ? Cast<UTextBlock>(Button->GetWidgetFromName(TEXT("Text_ActionName"))) : nullptr;
			const UUserWidget* Arrival = Cast<UUserWidget>(Guest.Preview()->GetChildAt(0));
			const UTextBlock* Body = Arrival ? Cast<UTextBlock>(Arrival->GetWidgetFromName(TEXT("BodyText"))) : nullptr;
			const UTextBlock* Channel = Arrival ? Cast<UTextBlock>(Arrival->GetWidgetFromName(TEXT("ChannelText"))) : nullptr;
			if (!TestTrue(TEXT("Arrival is visible in the initial preview"), Label && Body && Channel))
			{
				return true;
			}
			const bool bChinese = FTextLocalizationManager::Get().IsGameLocalizationPreviewEnabled();
			TestEqual(TEXT("Localized shortcut"), Label->GetText().ToString(), bChinese ? FString(TEXT("打开聊天")) : FString(TEXT("OPEN CHAT")));
			TestEqual(TEXT("Localized announcement"), Body->GetText().ToString(), bChinese ? FString(TEXT("Nova 加入了房间。")) : FString(TEXT("Nova joined the room.")));
			TestEqual(TEXT("Distinct system label"), Channel->GetText().ToString(), bChinese ? FString(TEXT("[系统]")) : FString(TEXT("[System]")));
			UFunction* Click = Button->FindFunction(TEXT("HandleButtonClicked"));
			if (!TestTrue(TEXT("Lobby chat action is clickable"), Click && Button->IsInteractionEnabled()))
			{
				return true;
			}
			Button->ProcessEvent(Click, nullptr);
			if (!TestTrue(TEXT("Bottom bar opens chat"), Guest.Chat->IsEditing()))
			{
				return true;
			}
			Advance(EStep::Click);
			break;
		}

		case EStep::Click:
		{
			TestFalse(TEXT("Bottom bar removes chat action while editing"), Guest.ShowsShortcut());
			Guest.Press(EKeys::Escape);
			TestFalse(TEXT("Cancel closes chat after clicking the action"), Guest.Chat->IsEditing());
			Guest.Lobby->GetDesiredFocusTarget()->SetUserFocus(Guest.Controller);
			Guest.Press(EKeys::Enter);
			if (!TestTrue(TEXT("Enter takes ready focus"), Guest.Chat->IsEditing()))
			{
				return true;
			}
			Advance(EStep::Edit);
			break;
		}

		case EStep::Edit:
			TestFalse(TEXT("Opening chat hides the shortcut"), Guest.ShowsShortcut());
			TestEqual(TEXT("One join in scrollback"), Guest.History()->GetChildrenCount(), 1);
			TestTrue(TEXT("Initial scrollback capture"), Guest.Capture(TEXT("Lobby-Open")));
			Guest.Input()->SetText(FText::FromString(TEXT("cancelled")));
			Guest.Press(EKeys::Escape);
			TestFalse(TEXT("Esc cancels"), Guest.Chat->IsEditing());
			TestTrue(TEXT("Esc clears the draft"), Guest.Input()->GetText().IsEmpty());
			if (!Send(TEXT("   ")))
			{
				return true;
			}
			TestEqual(TEXT("No echo for empty input"), Guest.Chat->GetHistory().Num(), 1);
			Guest.Press(EKeys::Enter);
			Guest.Input()->SetText(FText::FromString(FString::ChrN(201, TEXT('界'))));
			Guest.Press(EKeys::Enter);
			TestEqual(TEXT("Length notice is local"), Guest.Preview()->GetChildrenCount(), 1);
			TestEqual(TEXT("No length notice in host preview"), Host.Preview()->GetChildrenCount(), 2);
			Guest.Chat->Submit(TEXT("Take the left side."));
			Guest.Chat->Submit(TEXT("在左边集合"));
			Guest.Chat->Submit(TEXT("Cover me, please."));
			Guest.Chat->Submit(TEXT("收到，准备好了！"));
			Guest.Chat->Submit(TEXT("excess"));
			Advance(EStep::Preview);
			break;

		case EStep::Preview:
		{
			if (!Host.HasMessage(TEXT("收到，准备好了！")) || !Guest.HasMessage(TEXT("收到，准备好了！")))
			{
				return false;
			}
			TestEqual(TEXT("Only four accepted on host"), Host.Chat->GetHistory().Num() - Host.JoinCount(), 4);
			TestEqual(TEXT("Only four echoed"), Guest.Chat->GetHistory().Num() - Guest.JoinCount(), 4);
			TestEqual(TEXT("No rate limit notice in history"), Guest.Chat->GetHistory().Last().Body, FString(TEXT("收到，准备好了！")));
			for (const FPeer& Peer : Peers)
			{
				TestEqual(TEXT("Preview cap"), Peer.Preview()->GetChildrenCount(), 4);
				const UUserWidget* Last = Cast<UUserWidget>(Peer.Preview()->GetChildAt(3));
				const UTextBlock* Author = Last ? Cast<UTextBlock>(Last->GetWidgetFromName(TEXT("SenderText"))) : nullptr;
				TestTrue(TEXT("Only sender sees rate-limit notice"), Author && Author->GetText().IsEmpty() == (Peer.Chat == Guest.Chat));
			}
			TestTrue(TEXT("New arrivals do not displace the shortcut"), Guest.ShowsShortcut());
			TestTrue(TEXT("Recent messages capture"), Guest.Capture(TEXT("Lobby-Recent")));
			TestTrue(TEXT("Host lines capture"), Host.Capture(TEXT("Lobby-Host")));
			Advance(EStep::Faded, 6.7);
			break;
		}

		case EStep::Faded:
		{
			const UWidget* Preview = Guest.View->GetWidgetFromName(TEXT("PreviewPanel"));
			TestTrue(TEXT("Shortcut remains after messages fade"), Guest.ShowsShortcut());
			if (FApp::CanEverRender())
			{
				TestTrue(TEXT("The recent group fades"), Preview && (!Preview->IsVisible() || Preview->GetRenderOpacity() < 0.02f));
				TestTrue(TEXT("Faded capture"), Guest.Capture(TEXT("Lobby-Faded")));
			}
			Host.Chat->Submit(FString::ChrN(200, TEXT('界')));
			Host.Chat->Submit(TEXT("Keep an eye on the upper walkway. I'll cover the entrance."));
			Host.Chat->Submit(TEXT("下一局一起走右路，等大家到齐了再进。"));
			Advance(EStep::Review);
			break;
		}

		case EStep::Review:
			if (Guest.Chat->GetHistory().Num() < 8)
			{
				return false;
			}
			if (FApp::CanEverRender())
			{
				const UWidget* Preview = Guest.View->GetWidgetFromName(TEXT("PreviewPanel"));
				TestTrue(TEXT("New messages replay the preview"), Preview && Preview->IsVisible() && Preview->GetRenderOpacity() > 0.95f);
			}
			TestTrue(TEXT("Preview refresh capture"), Guest.Capture(TEXT("Lobby-Refresh")));
			Guest.Press(EKeys::Enter);
			TestTrue(TEXT("Reopen after fade"), Guest.Chat->IsEditing());
			TestEqual(TEXT("Scrollback excludes rejected messages"), Guest.History()->GetChildrenCount(), 8);
			Guest.Input()->SetText(FText::FromString(TEXT("Heading over now")));
			Advance(EStep::Scroll, 0.5);
			break;

		case EStep::Scroll:
		{
			if (FApp::CanEverRender())
			{
				TestTrue(TEXT("Scrollback opens at newest wrapped line"), Guest.History()->GetScrollOffsetOfEnd() > 0.0f
					&& FMath::IsNearlyEqual(Guest.History()->GetScrollOffset(), Guest.History()->GetScrollOffsetOfEnd(), 1.0f));
			}
			const UUserWidget* LongEntry = Cast<UUserWidget>(Guest.History()->GetChildAt(5));
			const UTextBlock* Message = LongEntry ? Cast<UTextBlock>(LongEntry->GetWidgetFromName(TEXT("BodyText"))) : nullptr;
			TestTrue(TEXT("Scrollback keeps the entire 200-character message"), Message && Message->GetText().ToString() == FString::ChrN(200, TEXT('界')));
			FTextLocalizationManager& Localization = FTextLocalizationManager::Get();
			if (!Localization.IsGameLocalizationPreviewEnabled())
			{
				Localization.EnableGameLocalizationPreview(TEXT("zh-Hans"));
				Localization.WaitForAsyncTasks();
				TestEqual(TEXT("Chinese chat hint refreshes"), Guest.Input()->GetHintText().ToString(), FString(TEXT("向房间里的所有人发送消息")));
				const UTextBlock* Label = LongEntry ? Cast<UTextBlock>(LongEntry->GetWidgetFromName(TEXT("ChannelText"))) : nullptr;
				TestTrue(TEXT("Existing lines refresh their channel"), Label && Label->GetText().ToString() == TEXT("[房间]"));
				Localization.DisableGameLocalizationPreview();
				Localization.WaitForAsyncTasks();
				TestEqual(TEXT("English chat hint restored"), Guest.Input()->GetHintText().ToString(), FString(TEXT("Send a message to the room")));
			}
			TestTrue(TEXT("Scrollback capture"), Guest.Capture(TEXT("Lobby-Scrollback")));
			Guest.History()->SetScrollOffset(0.0f);
			Host.Chat->Submit(TEXT("Let's go!"));
			Advance(EStep::Controls, 0.5);
			break;
		}

		case EStep::Controls:
		{
			if (!Guest.HasMessage(TEXT("Let's go!")))
			{
				return false;
			}
			if (FApp::CanEverRender())
			{
				TestTrue(TEXT("A new message preserves scrollback position"), Guest.History()->GetScrollOffset() < 1.0f);
			}
			TestTrue(TEXT("History capture"), Guest.Capture(TEXT("Lobby-History")));
			TestEqual(TEXT("Incoming messages preserve the draft"), Guest.Input()->GetText().ToString(), FString(TEXT("Heading over now")));
			Guest.Press(EKeys::Tab);
			TestTrue(TEXT("Tab does not leave chat"), Guest.Chat->IsEditing());
			Guest.Press(EKeys::Escape);
			UWidget* Seat = Guest.Lobby->GetWidgetFromName(TEXT("Team2Slot2"));
			if (!TestNotNull(TEXT("Free lobby seat"), Seat))
			{
				return true;
			}
			Seat->SetUserFocus(Guest.Controller);
			Guest.Press(EKeys::Enter);
			if (!TestTrue(TEXT("Enter on a seat opens chat"), Guest.Chat->IsEditing()))
			{
				return true;
			}
			Guest.Press(EKeys::Escape);
			TestTrue(TEXT("Escape restores seat focus"), Seat->HasAnyUserFocus() || Seat->HasFocusedDescendants());
			Guest.Press(EKeys::SpaceBar);
			Advance(EStep::Seat, 0.5);
			break;
		}

		case EStep::Seat:
		{
			const APlayerState* Occupant = Lobby ? Lobby->GetSlotOccupant(2, 2) : nullptr;
			if (!TestTrue(TEXT("Space switches seats"), Occupant && Occupant->GetPlayerId() == Guest.State->GetPlayerId()))
			{
				return true;
			}
			TestEqual(TEXT("Changing seats never announces a join"), Guest.JoinCount(), 1);
			Guest.Lobby->OpenControlsOverlay();
			Advance(EStep::Help);
			break;
		}

		case EStep::Help:
		{
			TestFalse(TEXT("Controls hide the shortcut"), Guest.ShowsShortcut());
			TestTrue(TEXT("Let controls handle Enter"), ChatBlocked());
			Guest.Lobby->CloseControlsOverlay();
			Guest.Lobby->RequestLeaveLobby();
			Advance(EStep::Confirm);
			break;
		}

		case EStep::Confirm:
			if (UCommonActivatableWidget* Dialog = Guest.GetLayer(TEXT("UI.Layer.Modal")))
			{
				TestFalse(TEXT("Confirmation hides the shortcut"), Guest.ShowsShortcut());
				TestTrue(TEXT("Confirmation owns Enter"), ChatBlocked());
				Dialog->DeactivateWidget();
				Advance(EStep::Gamepad, 0.5);
			}
			break;

		case EStep::Gamepad:
		{
			TestTrue(TEXT("Closing modal restores the shortcut"), Guest.ShowsShortcut());
			UCommonInputSubsystem* Input = UCommonInputSubsystem::Get(Guest.Controller->GetLocalPlayer());
			if (!TestNotNull(TEXT("Local input method"), Input))
			{
				return true;
			}
			Input->SetCurrentInputType(ECommonInputType::Gamepad);
			Advance(EStep::Keyboard, 0.5);
			break;
		}

		case EStep::Keyboard:
		{
			UCommonInputSubsystem* Input = UCommonInputSubsystem::Get(Guest.Controller->GetLocalPlayer());
			TestEqual(TEXT("Gamepad input active"), Input->GetCurrentInputType(), ECommonInputType::Gamepad);
			TestFalse(TEXT("No keyboard-only chat action for gamepad"), Guest.ShowsShortcut());
			TestFalse(TEXT("The gamepad does not advertise a keyboard shortcut"), Guest.Chat->HasChatShortcut());
			TestTrue(TEXT("Gamepad bar capture"), Guest.Capture(TEXT("Lobby-Gamepad")));
			Input->SetCurrentInputType(ECommonInputType::MouseAndKeyboard);
			Advance(EStep::Ready, 0.5);
			break;
		}

		case EStep::Ready:
		{
			const UCommonBoundActionBar* Bar = Guest.Lobby->ResolveCommonBoundActionBar();
			TestTrue(TEXT("Keyboard restores one chat button alongside Controls and Leave"),
				Guest.ShowsShortcut() && Bar && Bar->GetAllEntries().Num() == 3);
			Guest.Lobby->GetDesiredFocusTarget()->SetUserFocus(Guest.Controller);
			Guest.Press(EKeys::SpaceBar);
			Advance(EStep::Countdown);
			break;
		}

		case EStep::Countdown:
			if (!Lobby || !Lobby->AreAllPlayersReady() || !Host.Lobby || !Host.Lobby->GetLobbySnapshot().bCanUseLobbyAction)
			{
				return false;
			}
			Host.Lobby->GetDesiredFocusTarget()->SetUserFocus(Host.Controller);
			Host.Press(EKeys::Enter);
			if (!TestTrue(TEXT("Enter on Start opens chat"), Host.Chat->IsEditing() && !Lobby->IsCountingDown()))
			{
				return true;
			}
			Host.Press(EKeys::Escape);
			Host.Press(EKeys::SpaceBar);
			TestTrue(TEXT("Space on Start begins the countdown"), Lobby->IsCountingDown());
			Advance(EStep::Travel, 0.75);
			break;

		case EStep::Travel:
			Guest.FocusViewport();
			if (!TestTrue(TEXT("Lobby countdown active"), Lobby && Lobby->IsCountingDown()) || !Send(TEXT("ready!")))
			{
				return true;
			}
			Guest.Press(EKeys::Enter);
			Guest.Input()->SetText(FText::FromString(TEXT("do not send during travel")));
			Advance(EStep::InMatch);
			break;

		case EStep::InMatch:
			if (!Game || !Guest.World->GetMapName().EndsWith(TEXT("PVP_Resize_and_Design"))
				|| !Cast<UArenaHUDLayout>(Guest.GetLayer(TEXT("UI.Layer.Game"))))
			{
				return false;
			}
			TestTrue(TEXT("Countdown submission retained"), Guest.HasMessage(TEXT("ready!")));
			TestFalse(TEXT("Travel cancels composition"), Guest.Chat->IsEditing());
			TestFalse(TEXT("No draft submission"), Host.HasMessage(TEXT("do not send during travel")));
			Advance(EStep::OpenMatch, 1.0);
			break;

		case EStep::OpenMatch:
			TestTrue(TEXT("Combat shortcut is in the HUD list"), Guest.ShowsShortcut());
			TestNull(TEXT("No duplicate in the lobby bar"), Guest.LobbyShortcut());
			TestTrue(TEXT("Match shortcut capture"), Guest.Capture(TEXT("Match-Shortcut")));
			Guest.FocusViewport();
			Guest.Press(EKeys::Enter);
			if (!TestTrue(TEXT("Match accepts Enter"), Guest.Chat->IsEditing()))
			{
				return true;
			}
			Advance(EStep::Pause, 0.75);
			break;

		case EStep::Pause:
		{
			TestTrue(TEXT("Match capture"), Guest.Capture(TEXT("Match-Chat")));
			TestFalse(TEXT("Editing hides HUD shortcut"), Guest.ShowsShortcut());
			TestTrue(TEXT("Match input retains focus"), Guest.Input()->HasAnyUserFocus() || Guest.Input()->HasFocusedDescendants());
			if (AArenaPlayerController* Player = Cast<AArenaPlayerController>(Guest.Controller); Player && Player->GetPawn())
			{
				const FVector OriginalInput = Player->GetPawn()->GetPendingMovementInputVector();
				Player->Input_Move(FInputActionValue(FVector2D(0.0, 1.0)));
				TestEqual(TEXT("Composing blocks movement input"), Player->GetPawn()->GetPendingMovementInputVector(), OriginalInput);
				Guest.Press(EKeys::Tab);
				TestNull(TEXT("No scoreboard while typing"), Guest.GetLayer(TEXT("UI.Layer.GameMenu")));
			}
			Guest.Press(EKeys::Escape);
			TestFalse(TEXT("Escape cancels in a match"), Guest.Chat->IsEditing());
			TestNull(TEXT("Cancel does not open pause"), Guest.GetLayer(TEXT("UI.Layer.Menu")));
			UClass* PauseClass = LoadClass<UArenaPauseMenuWidget>(nullptr, TEXT("/Game/UI/Hud/W_ArenaGamePauseMenu.W_ArenaGamePauseMenu_C"));
			UCommonUIExtensions::PushContentToLayer_ForPlayer(Guest.Controller->GetLocalPlayer(),
				FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Menu")), PauseClass);
			Advance(EStep::Resume);
			break;
		}

		case EStep::Resume:
			if (UArenaPauseMenuWidget* Pause = Cast<UArenaPauseMenuWidget>(Guest.GetLayer(TEXT("UI.Layer.Menu"))))
			{
				TestFalse(TEXT("Pause hides the shortcut"), Guest.ShowsShortcut());
				TestTrue(TEXT("Pause menu owns Enter"), ChatBlocked());
				Pause->RequestResume();
				Advance(EStep::Playing, 0.75);
			}
			break;

		case EStep::Playing:
			if (Host.World->GetSubsystem<UArenaGamePhaseSubsystem>()->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing"))))
			{
				if (FApp::CanEverRender())
				{
					// Wait for the remote client to receive the start of combat.
					Advance(EStep::Fire, 1.5);
				}
				else
				{
					AddInfo(TEXT("Scoreboard animation and death effects require a rendering RHI."));
					Advance(EStep::Result, 1.0);
				}
			}
			break;

		case EStep::Fire:
		{
			const AArenaPlayerState* OnServer = Host.FindMember(Guest);
			const UArenaAbilitySystemComponent* Remote = OnServer ? OnServer->GetArenaAbilitySystemComponent() : nullptr;
			const UArenaAbilitySystemComponent* Local = Guest.State->GetArenaAbilitySystemComponent();
			if (!Remote || !Guest.Controller->GetPawn() || Local->GetAvatarActor() != Guest.Controller->GetPawn())
			{
				return false;
			}
			const bool bReady = Local->GetActivatableAbilities().ContainsByPredicate([Remote, PrimaryInput](const FGameplayAbilitySpec& Spec)
			{
				return Spec.GetDynamicSpecSourceTags().HasTagExact(PrimaryInput) && Remote->FindAbilitySpecFromHandle(Spec.Handle);
			});
			if (!bReady)
			{
				if (Now + 30.0 < Until)
				{
					return false;
				}
				AddError(TEXT("Primary grenade did not replicate after warmup."));
				for (const FGameplayAbilitySpec& Spec : Local->GetActivatableAbilities())
				{
					AddInfo(FString::Printf(TEXT("%s %s"), *GetNameSafe(Spec.Ability), *Spec.GetDynamicSpecSourceTags().ToString()));
				}
				return true;
			}
			Guest.FocusViewport();
			CastChecked<AArenaPlayerController>(Guest.Controller)->Input_AbilityInputTagPressed(PrimaryInput);
			Advance(EStep::HoldFire, 0.1);
			break;
		}

		case EStep::HoldFire:
			if (!TestTrue(TEXT("Fire input is held before chat"), Guest.IsPressed(PrimaryInput)))
			{
				for (const FGameplayAbilitySpec& Spec : Guest.State->GetArenaAbilitySystemComponent()->GetActivatableAbilities())
				{
					AddInfo(FString::Printf(TEXT("%s %s (pressed %d)"), *GetNameSafe(Spec.Ability), *Spec.GetDynamicSpecSourceTags().ToString(), Spec.InputPressed));
				}
			}
			Guest.Press(EKeys::Enter);
			TestTrue(TEXT("Enter while firing opens chat"), Guest.Chat->IsEditing());
			Advance(EStep::ReleaseFire);
			break;

		case EStep::ReleaseFire:
			TestFalse(TEXT("Chat releases held fire"), Guest.IsPressed(PrimaryInput));
			CastChecked<AArenaPlayerController>(Guest.Controller)->Input_AbilityInputTagReleased(PrimaryInput);
			Guest.Press(EKeys::Escape);
			Advance(EStep::ShowScores, 0.5);
			break;

		case EStep::ShowScores:
			Guest.FocusViewport();
			CastChecked<AArenaPlayerController>(Guest.Controller)->Input_AbilityInputTagPressed(ScoreboardInput);
			Advance(EStep::Scores, 0.0);
			break;

		case EStep::Scores:
		{
			// The ability pushes the scoreboard asynchronously, and the stack animates its removal.
			const UCommonActivatableWidget* Scores = Guest.GetLayer(TEXT("UI.Layer.GameMenu"));
			const bool bOpen = Scores && Scores->IsActivated() && Guest.IsPressed(ScoreboardInput);
			if (!bOpen && Now < NextCheck + 5.0)
			{
				return false;
			}
			if (!TestTrue(TEXT("Held scoreboard appears before opening chat"), bOpen))
			{
				return true;
			}
			Guest.Press(EKeys::Enter);
			TestTrue(TEXT("Chat takes priority over the held scoreboard"), Guest.Chat->IsEditing());
			Advance(EStep::ReleaseScores, 0.0);
			break;
		}

		case EStep::ReleaseScores:
		{
			const UCommonActivatableWidget* Scores = Guest.GetLayer(TEXT("UI.Layer.GameMenu"));
			const bool bHeld = Guest.IsPressed(ScoreboardInput);
			if ((Scores || bHeld) && Now < NextCheck + 5.0)
			{
				return false;
			}
			TestFalse(TEXT("Opening chat releases scoreboard input"), bHeld);
			TestNull(TEXT("Opening chat closes the scoreboard"), Scores);
			TestTrue(TEXT("Chat retains focus after releasing Tab"), Guest.Chat->IsEditing());
			CastChecked<AArenaPlayerController>(Guest.Controller)->Input_AbilityInputTagReleased(ScoreboardInput);
			if (Guest.Chat->IsEditing())
			{
				Guest.Press(EKeys::Escape);
			}
			Advance(EStep::Eliminate, 0.75);
			break;
		}

		case EStep::Eliminate:
		{
			AArenaPlayerState* Target = Host.FindMember(Guest);
			if (!TestNotNull(TEXT("Remote player on the server"), Target)
				|| !TestNotNull(TEXT("Remote pawn on its owning client"), Guest.Controller->GetPawn<APawn>()))
			{
				return true;
			}
			UArenaHealthComponent* Health = UArenaHealthComponent::FindHealthComponent(Target->GetArenaAbilitySystemComponent()->GetAvatarActor());
			if (!TestNotNull(TEXT("Server health component"), Health))
			{
				return true;
			}
			OriginalPawn = Guest.Controller->GetPawn();
			UGameplayEffect* Effect = NewObject<UGameplayEffect>();
			Effect->DurationPolicy = EGameplayEffectDurationType::Instant;
			FGameplayModifierInfo& Damage = Effect->Modifiers.AddDefaulted_GetRef();
			Damage.Attribute = UArenaHealthSet::GetDamageAttribute();
			Damage.ModifierOp = EGameplayModOp::Additive;
			Damage.ModifierMagnitude = FScalableFloat(200.0f);
			UAbilitySystemComponent* Source = Host.State->GetAbilitySystemComponent();
			FGameplayEffectSpec Spec(Effect, Source->MakeEffectContext(), 1.0f);
			// The stationary test players never leave spawn protection.
			Spec.AddDynamicAssetTag(TAG_Gameplay_DamageSelfDestruct);
			Source->ApplyGameplayEffectSpecToTarget(Spec, Target->GetAbilitySystemComponent());
			if (!TestEqual(TEXT("Lethal damage reaches the remote pawn"), Health->GetHealth(), 0.0f))
			{
				return true;
			}
			Advance(EStep::DeathView, 0.1);
			break;
		}

		case EStep::DeathView:
		{
			const AArenaPlayerCameraManager* Camera = Cast<AArenaPlayerCameraManager>(Guest.Controller->PlayerCameraManager);
			if (!Camera || !Camera->IsKillCameraActive())
			{
				return false;
			}
			Guest.FocusViewport();
			if (!Send(TEXT("waiting for respawn")))
			{
				return true;
			}
			Advance(EStep::Respawn, 0.5);
			break;
		}

		case EStep::Respawn:
			if (Host.HasMessage(TEXT("waiting for respawn")) && Guest.Controller->GetPawn()
				&& Guest.Controller->GetPawn() != OriginalPawn.Get())
			{
				AddInfo(TEXT("Message from the death camera reached the host before resuming play."));
				Advance(EStep::Result, 1.0);
			}
			break;

		case EStep::Result:
		{
			Guest.FocusViewport();
			if (!Send(TEXT("back in game")))
			{
				return true;
			}
			if (!FApp::CanEverRenderAudio())
			{
				// B_ArenaGameState stops its battle sound component when the post-game phase starts.
				AddInfo(TEXT("Run with -NonRealtimeAudio instead of -NoSound for the production finale and countdown."));
				Advance(EStep::Disconnect, 0.5);
				break;
			}
			FOutputDeviceNull Output;
			IConsoleManager::Get().ProcessUserConsoleInput(TEXT("Arena.MatchFinale 1"), Output, Host.World);
			if (!TestTrue(TEXT("Start production finale"), Host.World->GetGameState<AArenaGameState>()->GetMatchFinaleData().bActive))
			{
				return true;
			}
			Advance(EStep::Stats);
			break;
		}

		case EStep::Stats:
			if (Game->GetMatchFinaleStage() == EArenaMatchFinaleStage::PlayerStats)
			{
				Guest.FocusViewport();
				if (!Send(TEXT("good game")))
				{
					return true;
				}
				Host.Chat->Submit(TEXT("再来一局！"));
				Advance(EStep::NextMatch, 1.0);
			}
			break;

		case EStep::NextMatch:
			TestTrue(TEXT("Can chat while combat HUD is hidden"), Host.HasMessage(TEXT("good game")) && Guest.HasMessage(TEXT("再来一局！")));
			TestTrue(TEXT("Finale shortcut appears beside Tab and Esc"), Guest.ShowsShortcut(true));
			TestEqual(TEXT("Player lifecycle does not repeat arrivals"), Guest.JoinCount(), 1);
			TestTrue(TEXT("Stats capture"), Guest.Capture(TEXT("Finale-Stats")));
			Guest.FocusViewport();
			Guest.Press(EKeys::Right);
			TestEqual(TEXT("The guest can review highlights early"), Guest.ReportPage(), 1);
			TestEqual(TEXT("Guest review leaves the host on personal statistics"), Host.ReportPage(), 0);
			Guest.Press(EKeys::Left);
			TestEqual(TEXT("The guest can return to personal statistics"), Guest.ReportPage(), 0);

			if (FApp::CanEverRender())
			{
				CastChecked<AArenaPlayerController>(Guest.Controller)->Input_AbilityInputTagPressed(ScoreboardInput);
				Advance(EStep::FinaleScores, 0.0);
				break;
			}
			Advance(EStep::Verify);
			break;

		case EStep::FinaleScores:
		{
			if (!TestTrue(TEXT("Enter stays visible while opening the finale scoreboard"), Guest.ShowsShortcut(true)))
			{
				return true;
			}
			const UCommonActivatableWidget* Scores = Guest.GetLayer(TEXT("UI.Layer.GameMenu"));
			if (!Scores || !Scores->IsActivated() || !Guest.IsPressed(ScoreboardInput) || Now < NextCheck + 0.5)
			{
				return false;
			}
			CastChecked<AArenaPlayerController>(Guest.Controller)->Input_AbilityInputTagReleased(ScoreboardInput);
			Advance(EStep::DismissFinaleScores, 0.0);
			break;
		}

		case EStep::DismissFinaleScores:
			// Check every frame of the exit animation, including the first frame without the scoreboard.
			if (!TestTrue(TEXT("Enter stays visible while closing the finale scoreboard"), Guest.ShowsShortcut(true)))
			{
				return true;
			}
			if (Guest.GetLayer(TEXT("UI.Layer.GameMenu")) || Guest.IsPressed(ScoreboardInput))
			{
				return false;
			}
			TestTrue(TEXT("Finale after Tab capture"), Guest.Capture(TEXT("Finale-AfterTab")));
			Advance(EStep::Verify);
			break;

		case EStep::Verify:
			if (Game->GetMatchFinaleStage() == EArenaMatchFinaleStage::NextMatch)
			{
				Guest.FocusViewport();
				if (!Send(TEXT("one more")))
				{
					return true;
				}
				Guest.Press(EKeys::Enter);
				Advance(EStep::Leave, 1.0);
			}
			break;

		case EStep::Leave:
			TestTrue(TEXT("Lobby return countdown message reaches host"), Host.HasMessage(TEXT("one more")));
			TestTrue(TEXT("Chat remains usable before returning to the lobby"), Guest.Chat->IsEditing());
			TestFalse(TEXT("Editing hides the finale shortcut"), Guest.ShowsShortcut(true));
			Guest.Press(EKeys::Left);
			TestEqual(TEXT("Arrow keys edit chat without changing the report page"), Guest.ReportPage(), 1);
			TestTrue(TEXT("Lobby return countdown capture"), Guest.Capture(TEXT("Finale-Countdown")));
			Guest.Press(EKeys::Escape);
			TestFalse(TEXT("Cancel closes chat during finale"), Guest.Chat->IsEditing());
			TestNull(TEXT("Cancel does not open the exit dialog"), Guest.GetLayer(TEXT("UI.Layer.Modal")));
			Guest.FocusViewport();
			Guest.Press(EKeys::Left);
			TestEqual(TEXT("The guest can review statistics after closing chat"), Guest.ReportPage(), 0);
			TestEqual(TEXT("The host remains on the highlights page"), Host.ReportPage(), 1);
			Advance(EStep::Disconnect);
			break;

		case EStep::Disconnect:
			TestTrue(TEXT("Match chat reached server"), Host.HasMessage(TEXT("back in game")));
			LeavingChat = Guest.Chat;
			UGameplayStatics::OpenLevel(Guest.World, TEXT("/Engine/Maps/Entry"));
			Advance(EStep::Clear, 1.0);
			break;

		default:
			break;
		}
		return false;
	};
	return RunInLobby(*this, MoveTemp(CheckInput));
}

#endif // WITH_DEV_AUTOMATION_TESTS
