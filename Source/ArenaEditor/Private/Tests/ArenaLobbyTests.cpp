// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "ActiveSound.h"
#include "Animation/WidgetAnimation.h"
#include "AudioDevice.h"
#include "AudioThread.h"
#include "AssetCompilingManager.h"
#include "Audio/ArenaLobbyMusicWave.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Character/ArenaCharacter.h"
#include "CommonButtonBase.h"
#include "CommonInputBaseTypes.h"
#include "CommonInputSubsystem.h"
#include "CommonSessionSubsystem.h"
#include "CommonTextBlock.h"
#include "CommonUserTypes.h"
#include "Components/DynamicEntryBox.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Containers/Ticker.h"
#include "Editor.h"
#include "Engine/DataTable.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/NetConnection.h"
#include "Engine/NetDriver.h"
#include "Engine/PendingNetGame.h"
#include "Engine/Player.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/World.h"
#include "GameFramework/GameSession.h"
#include "GameFramework/PlayerController.h"
#include "GameMode/ArenaLobbyGameMode.h"
#include "GameState/ArenaLobbyGameState.h"
#include "GameplayTagContainer.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Input/CommonBoundActionBar.h"
#include "InputCoreTypes.h"
#include "Internationalization/TextLocalizationManager.h"
#include "IpConnection.h"
#include "IpNetDriver.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDeviceNull.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "MovieScene.h"
#include "OnlineSubsystem.h"
#include "OnlineSubsystemUtils.h"
#include "PlayInEditorDataTypes.h"
#include "Player/ArenaLocalPlayer.h"
#include "Player/ArenaPlayerState.h"
#include "PrimaryGameLayout.h"
#include "RenderingThread.h"
#include "Serialization/BufferArchive.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "ShaderCompiler.h"
#include "Slate/SceneViewport.h"
#include "Slate/WidgetRenderer.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"
#include "System/ArenaLobbySessionSubsystem.h"
#include "Teams/ArenaTeamCreationComponent.h"
#include "Tests/ArenaLobbyTestPlayerState.h"
#include "Tests/AutomationEditorCommon.h"
#include "TimerManager.h"
#include "UI/ArenaBoundActionButton.h"
#include "UI/ArenaConfirmationScreen.h"
#include "UI/ArenaLobbySlotWidget.h"
#include "UI/ArenaLobbyWidget.h"
#include "UI/ArenaMainMenuWidget.h"
#include "UI/ArenaMenuNavButton.h"
#include "UI/ArenaTabButtonBase.h"
#include "UI/ArenaTabListWidgetBase.h"
#include "UI/ArenaUIColorLibrary.h"
#include "UObject/CoreRedirects.h"
#include "Widgets/CommonActivatableWidgetContainer.h"
#include "Widgets/SViewport.h"

namespace ArenaLobbyTests
{
	UWidgetAnimation* FindAnimation(UUserWidget* Widget, FName Name)
	{
		const UWidgetBlueprintGeneratedClass* WidgetClass = CastChecked<UWidgetBlueprintGeneratedClass>(Widget->GetClass());
		for (UWidgetAnimation* Animation : WidgetClass->Animations)
		{
			if (Animation && Animation->GetMovieScene() && Animation->GetMovieScene()->GetFName() == Name)
			{
				return Animation;
			}
		}
		return nullptr;
	}

	bool IsPlayingSeatAnimation(UArenaLobbySlotWidget* Row, FName Name)
	{
		UWidgetAnimation* Animation = FindAnimation(Row, Name);
		return Animation && Row->IsAnimationPlaying(Animation);
	}

	float GetCardScalar(UArenaLobbySlotWidget* Row, FName Parameter)
	{
		const UImage* Card = Row ? Cast<UImage>(Row->GetWidgetFromName(TEXT("CardBackground"))) : nullptr;
		const UMaterialInstanceDynamic* Material = Card ? Cast<UMaterialInstanceDynamic>(Card->GetBrush().GetResourceObject()) : nullptr;
		float Value = -1.0f;
		return Material && Material->GetScalarParameterValue(Parameter, Value) ? Value : -1.0f;
	}

	bool ShowsGuestStatus(UArenaLobbySlotWidget* Row, bool bReady)
	{
		const UWidget* Badge = Row ? Row->GetWidgetFromName(TEXT("ReadyBadge")) : nullptr;
		const UTextBlock* Label = Row ? Cast<UTextBlock>(Row->GetWidgetFromName(TEXT("ReadyLabel"))) : nullptr;
		const FText Expected = bReady ? NSLOCTEXT("ArenaLobbySlot", "GuestReady", "READY")
			: NSLOCTEXT("ArenaLobbySlot", "GuestNotReady", "NOT READY");
		return Badge && Badge->IsVisible() && Label && Label->IsVisible() && Label->GetText().EqualTo(Expected)
			&& GetCardScalar(Row, TEXT("Confirmed")) == (bReady ? 1.0f : 0.0f);
	}

	struct FLobbyTestContext
	{
		UGameInstance* GameInstance = nullptr;
		UWorld* World = nullptr;
		UGameViewportClient* ViewportClient = nullptr;
		TSharedPtr<SViewport> ViewportWidget;
		TSharedPtr<FSceneViewport> SceneViewport;
		UArenaLocalPlayer* LocalPlayer = nullptr;
		APlayerController* PlayerController = nullptr;

		bool Initialize()
		{
			GameInstance = NewObject<UGameInstance>(GEngine);
			if (!GameInstance)
			{
				return false;
			}

			GameInstance->InitializeStandalone();
			World = GameInstance->GetWorld();
			if (!World)
			{
				return false;
			}

			if (FWorldContext* WorldContext = GEngine->GetWorldContextFromWorld(World))
			{
				ViewportClient = NewObject<UGameViewportClient>(GEngine);
				if (ViewportClient)
				{
					ViewportClient->Init(*WorldContext, GameInstance);
					WorldContext->GameViewport = ViewportClient;
					// Give the action router a real viewport to apply the lobby input mode to.
					ViewportWidget = SNew(SViewport);
					SceneViewport = FSceneViewport::Create(ViewportClient, ViewportWidget);
					ViewportClient->Viewport = SceneViewport.Get();
				}
			}

			const FURL InitURL(nullptr, TEXT("/Game/Maps/Lobby?listen?game=/Game/Blueprints/Game/GameMode/B_LobbyGameMode.B_LobbyGameMode_C"), TRAVEL_Absolute);

			World->SetGameMode(InitURL);
			World->InitializeActorsForPlay(InitURL);
			World->BeginPlay();

			PlayerController = World->SpawnActor<APlayerController>();
			LocalPlayer = NewObject<UArenaLocalPlayer>(GEngine);
			if (!PlayerController || !LocalPlayer)
			{
				return false;
			}

			LocalPlayer->ViewportClient = ViewportClient;
			GameInstance->AddLocalPlayer(LocalPlayer, FPlatformUserId::CreateFromInternalId(0));
			PlayerController->SetPlayer(LocalPlayer);
			return true;
		}

		void Shutdown()
		{
			if (World && World->HasBegunPlay())
			{
				World->EndPlay(EEndPlayReason::Destroyed);
			}

			if (GameInstance)
			{
				if (ViewportClient)
				{
					ViewportClient->Viewport = nullptr;
				}
				SceneViewport.Reset();
				ViewportWidget.Reset();
				if (FWorldContext* WorldContext = GameInstance->GetWorldContext())
				{
					WorldContext->GameViewport = nullptr;
				}
				GameInstance->Shutdown();
			}

			if (World)
			{
				World->DestroyWorld(false);
				GEngine->DestroyWorldContext(World);
			}
		}
	};

	bool CheckColorClose(const FLinearColor& Actual, const FLinearColor& Expected)
	{
		return FMath::IsNearlyEqual(Actual.R, Expected.R, 0.02f)
			&& FMath::IsNearlyEqual(Actual.G, Expected.G, 0.02f)
			&& FMath::IsNearlyEqual(Actual.B, Expected.B, 0.02f);
	}

	void FlushActionBarTick()
	{
		FTSTicker::GetCoreTicker().Tick(0.016f);
		FTSTicker::GetCoreTicker().Tick(0.016f);
	}

	void CapturePreviewIfRendering(UUserWidget* Widget, const FString& FileName, const FVector2D& Size = FVector2D(1920.0f, 1080.0f))
	{
		if (!FApp::CanEverRender() || !Widget)
		{
			return;
		}

		FAssetCompilingManager::Get().FinishAllCompilation();
		if (GShaderCompilingManager)
		{
			GShaderCompilingManager->FinishAllCompilation();
		}

		TSharedRef<SWidget> SlateWidget = Widget->TakeWidget();
		FWidgetRenderer Renderer(false, true);
		for (int32 Warmup = 0; Warmup < 3; ++Warmup)
		{
			Renderer.DrawWidget(SlateWidget, Size);
			FlushRenderingCommands();
			FAssetCompilingManager::Get().FinishAllCompilation();
			if (GShaderCompilingManager)
			{
				GShaderCompilingManager->FinishAllCompilation();
			}
		}

		UTextureRenderTarget2D* RenderTarget = Renderer.DrawWidget(SlateWidget, Size);
		FlushRenderingCommands();
		if (!RenderTarget)
		{
			return;
		}

		FBufferArchive PngBytes;
		if (FImageUtils::ExportRenderTarget2DAsPNG(RenderTarget, PngBytes))
		{
			const FString OutputDir = FPaths::ProjectSavedDir() / TEXT("Automation/Lobby");
			IFileManager::Get().MakeDirectory(*OutputDir, true);
			FFileHelper::SaveArrayToFile(PngBytes, *(OutputDir / FileName));
		}
	}

	AArenaPlayerState* SpawnLobbyPlayer(
		UWorld* World,
		AArenaLobbyGameState* LobbyGameState,
		const FString& PlayerName,
		int32 TeamId,
		uint8 CompressedPing,
		int32 PlayerId)
	{
		AArenaPlayerState* PlayerState = World->SpawnActor<AArenaPlayerState>();
		if (!PlayerState)
		{
			return nullptr;
		}

		PlayerState->SetPlayerName(PlayerName);
		PlayerState->SetCompressedPing(CompressedPing);
		PlayerState->SetPlayerId(PlayerId);
		if (!LobbyGameState->PlayerArray.Contains(PlayerState))
		{
			LobbyGameState->AddPlayerState(PlayerState);
		}
		else
		{
			LobbyGameState->OnLobbyStateChanged.Broadcast();
		}
		if (TeamId != INDEX_NONE)
		{
			for (int32 Index = 0; Index < AArenaLobbyGameState::SlotsPerTeam; ++Index)
			{
				if (LobbyGameState->TrySeatPlayer(PlayerState, TeamId, Index) == EArenaLobbySeatResult::Seated)
				{
					return PlayerState;
				}
			}
			return nullptr;
		}
		return PlayerState;
	}

	USoundBase* LoadReadyFeedback(bool bReady)
	{
		return LoadObject<USoundBase>(nullptr, bReady
			? TEXT("/Game/Audio/Sounds/UI/S_UI_Lobby_Select.S_UI_Lobby_Select")
			: TEXT("/Game/Audio/Sounds/UI/S_UI_SubMenu_Back.S_UI_SubMenu_Back"));
	}

	const USoundBase* LoadReadyDrums()
	{
		return LoadObject<USoundBase>(nullptr, TEXT("/Game/Audio/Sounds/UI/S_UI_Lobby_Ready.S_UI_Lobby_Ready"));
	}

	int32 CountLocalUISounds(UWorld* World, const USoundBase* Sound, uint32* OutInstanceId = nullptr)
	{
		if (OutInstanceId)
		{
			*OutInstanceId = 0;
		}
		FAudioDeviceHandle Device = World->GetAudioDevice();
		if (!Device || !Sound)
		{
			return 0;
		}

		int32 Count = 0;
		FAudioThread::RunCommandOnAudioThread([&Device, &Count, Sound, OutInstanceId, WorldId = World->GetUniqueID()]()
		{
			for (const FActiveSound* Playing : Device->GetActiveSounds())
			{
				if (Playing && Playing->GetWorldID() == WorldId && Playing->GetSound() == Sound && Playing->bIsUISound)
				{
					++Count;
					if (OutInstanceId)
					{
						*OutInstanceId = Playing->GetInstanceID();
					}
				}
			}
		});
		FAudioCommandFence Fence;
		Fence.BeginFence();
		Fence.Wait();
		return Count;
	}

	// Use the same UFUNCTION bound to the underlying Slate button for all CommonUI buttons.
	bool InvokeCommonButtonClick(UUserWidget* Widget)
	{
		UCommonButtonBase* Button = Cast<UCommonButtonBase>(Widget);
		if (!Button || !Button->IsInteractionEnabled())
		{
			return false;
		}
		if (UFunction* ClickFunc = Button->FindFunction(TEXT("HandleButtonClicked")))
		{
			Button->ProcessEvent(ClickFunc, nullptr);
			return true;
		}
		return false;
	}

	void CleanupMockConnection(UIpConnection* Connection)
	{
		if (Connection)
		{
			Connection->SetConnectionState(USOCK_Closed);
			Connection->SetClientLoginState(EClientLoginState::CleanedUp);
			Connection->PlayerController = nullptr;
			Connection->Driver = nullptr;
		}
	}

	UArenaBoundActionButton* FindBoundActionButton(const UCommonBoundActionBar* ActionBar, FName ActionName)
	{
		if (!ActionBar)
		{
			return nullptr;
		}

		for (UUserWidget* Entry : ActionBar->GetAllEntries())
		{
			if (UArenaBoundActionButton* Button = Cast<UArenaBoundActionButton>(Entry))
			{
				if (Button->GetRepresentedActionName() == ActionName)
				{
					return Button;
				}
			}
		}

		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyDelayedSlotConflictTest, "Arena.UI.Lobby.DelayedSlotConflict",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbyDelayedSlotConflictTest::RunTest(const FString& Parameters)
{
	ArenaLobbyTests::FLobbyTestContext Context;
	int32 FirstConflicts = 0;
	int32 LatestConflicts = 0;
	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	if (!TestTrue(TEXT("Lobby context initialized"), Context.Initialize()))
	{
		return false;
	}

	AArenaLobbyGameState* Lobby = Context.World->GetGameState<AArenaLobbyGameState>();
	AArenaLobbyTestPlayerState* Player = Context.World->SpawnActor<AArenaLobbyTestPlayerState>();
	if (!TestNotNull(TEXT("Lobby game state"), Lobby) || !TestNotNull(TEXT("Local requester"), Player))
	{
		return false;
	}

	Context.PlayerController->PlayerState = Player;
	Player->SetOwner(Context.PlayerController);
	if (!TestTrue(TEXT("Requester starts seated"), Lobby->TrySeatPlayer(Player, 1, 0) == EArenaLobbySeatResult::Seated)
		|| !TestNotNull(TEXT("First rival seated"), ArenaLobbyTests::SpawnLobbyPlayer(Context.World, Lobby, TEXT("RivalA"), 2, 0, 2))
		|| !TestNotNull(TEXT("Second rival seated"), ArenaLobbyTests::SpawnLobbyPlayer(Context.World, Lobby, TEXT("RivalB"), 2, 0, 3)))
	{
		return false;
	}

	// Both seats were claimed before the server processed the clicks. The player
	// selects the second seat before the first reliable reply reaches the client.
	Player->RequestLobbySlot(2, 0, FSimpleDelegate::CreateLambda([&FirstConflicts]()
	{
		++FirstConflicts;
	}));
	Player->RequestLobbySlot(2, 1, FSimpleDelegate::CreateLambda([&LatestConflicts]()
	{
		++LatestConflicts;
	}));
	if (!TestEqual(TEXT("Server sent one conflict for each request"), Player->ConflictReplies.Num(), 2))
	{
		return false;
	}

	Player->DeliverConflictReply(0);
	TestEqual(TEXT("The old reply cannot show the superseded conflict"), FirstConflicts, 0);
	TestEqual(TEXT("The old reply cannot trigger the latest callback"), LatestConflicts, 0);

	Player->DeliverConflictReply(1);
	TestEqual(TEXT("The latest callback survived the old reply"), LatestConflicts, 1);
	Player->DeliverConflictReply(1);
	TestEqual(TEXT("A duplicate reply cannot repeat the feedback"), LatestConflicts, 1);
	TestEqual(TEXT("The superseded callback never fired"), FirstConflicts, 0);
	TestTrue(TEXT("Both rejected moves preserve the original seat"), Lobby->GetSlotOccupant(1, 0) == Player);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyAuthoritativeStateAndHandoffTest, "Arena.UI.Lobby.AuthoritativeStateAndHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbyAuthoritativeStateAndHandoffTest::RunTest(const FString& Parameters)
{
	ArenaLobbyTests::FLobbyTestContext Context;
	if (!TestTrue(TEXT("Test context initialized with B_LobbyGameMode"), Context.Initialize()))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	UClass* LobbyGameModeClass = LoadClass<AArenaLobbyGameMode>(nullptr, TEXT("/Game/Blueprints/Game/GameMode/B_LobbyGameMode.B_LobbyGameMode_C"));
	if (!TestNotNull(TEXT("B_LobbyGameMode loads as AArenaLobbyGameMode"), LobbyGameModeClass))
	{
		return false;
	}

	TestTrue(TEXT("Lobby blueprint directly inherits AArenaLobbyGameMode"),
		LobbyGameModeClass->GetSuperClass() == AArenaLobbyGameMode::StaticClass());
	const FCoreRedirectObjectName LegacyClass(FString(TEXT("/Script/Arena.LobbyGameMode")));
	const FCoreRedirectObjectName CurrentClass = FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Class, LegacyClass);
	TestEqual(TEXT("Legacy lobby class references resolve to the renamed mode"),
		CurrentClass.ToString(), AArenaLobbyGameMode::StaticClass()->GetPathName());

	const AArenaLobbyGameMode* LobbyGameModeCDO = LobbyGameModeClass->GetDefaultObject<AArenaLobbyGameMode>();
	if (TestNotNull(TEXT("B_LobbyGameMode CDO exists"), LobbyGameModeCDO))
	{
		TestTrue(TEXT("B_LobbyGameMode uses AArenaLobbyGameState"),
			LobbyGameModeCDO->GameStateClass && LobbyGameModeCDO->GameStateClass->IsChildOf(AArenaLobbyGameState::StaticClass()));
		TestTrue(TEXT("B_LobbyGameMode uses AArenaPlayerState"),
			LobbyGameModeCDO->PlayerStateClass && LobbyGameModeCDO->PlayerStateClass->IsChildOf(AArenaPlayerState::StaticClass()));
		TestTrue(TEXT("B_LobbyGameMode enables seamless travel"), LobbyGameModeCDO->bUseSeamlessTravel);
	}

	AArenaLobbyGameMode* LobbyGameMode = Context.World->GetAuthGameMode<AArenaLobbyGameMode>();
	AArenaLobbyGameState* LobbyGameState = Context.World->GetGameState<AArenaLobbyGameState>();
	if (!TestNotNull(TEXT("World AuthorityGameMode is AArenaLobbyGameMode"), LobbyGameMode)
		|| !TestNotNull(TEXT("World GameState is AArenaLobbyGameState"), LobbyGameState))
	{
		return false;
	}

	int32 StateChangedCount = 0;
	FDelegateHandle StateChangedHandle = LobbyGameState->OnLobbyStateChanged.AddLambda([&StateChangedCount]()
	{
		++StateChangedCount;
	});

	TArray<APlayerController*> Controllers;
	TArray<AArenaPlayerState*> PlayerStates;
	for (int32 Index = 0; Index < 4; ++Index)
	{
		APlayerController* PC = (Index == 0) ? Context.PlayerController : Context.World->SpawnActor<APlayerController>();
		AArenaPlayerState* PS = Context.World->SpawnActor<AArenaPlayerState>();
		if (!TestNotNull(TEXT("PlayerController valid"), PC) || !TestNotNull(TEXT("PlayerState valid"), PS))
		{
			LobbyGameState->OnLobbyStateChanged.Remove(StateChangedHandle);
			return false;
		}

		PS->SetPlayerId(100 + Index);
		PS->SetPlayerName(FString::Printf(TEXT("Pilot_%d"), Index + 1));
		PC->PlayerState = PS;
		PS->SetOwner(PC);
		if (Index > 0)
		{
			PC->Player = NewObject<UPlayer>(PC);
		}
		if (!LobbyGameState->PlayerArray.Contains(PS))
		{
			LobbyGameState->AddPlayerState(PS);
		}
		LobbyGameMode->PostLogin(PC);

		Controllers.Add(PC);
		PlayerStates.Add(PS);
	}

	TestEqual(TEXT("Authoritative HostPlayerState is the local listen host"),
		LobbyGameState->GetHostPlayerState(), Cast<APlayerState>(PlayerStates[0]));
	TestEqual(TEXT("Player 1 assigned to Team 1"), PlayerStates[0]->GetTeamId(), 1);
	TestEqual(TEXT("Player 2 assigned to Team 2"), PlayerStates[1]->GetTeamId(), 2);
	TestEqual(TEXT("Player 3 assigned to Team 1"), PlayerStates[2]->GetTeamId(), 1);
	TestEqual(TEXT("Player 4 assigned to Team 2"), PlayerStates[3]->GetTeamId(), 2);
	TestTrue(TEXT("OnLobbyStateChanged broadcast on membership/host updates"), StateChangedCount >= 4);

	// A seat is a stable row, including when the first row of a team is empty.
	PlayerStates[1]->RequestLobbySlot(2, 2);
	TestNull(TEXT("Moving to the last row frees the first row"), LobbyGameState->GetSlotOccupant(2, 0));
	TestTrue(TEXT("Second row stays put"), LobbyGameState->GetSlotOccupant(2, 1) == PlayerStates[3]);
	TestTrue(TEXT("Same-team move reaches requested row"), LobbyGameState->GetSlotOccupant(2, 2) == PlayerStates[1]);
	const TSharedRef<int32> ConflictCount = MakeShared<int32>(0);
	const FSimpleDelegate OnConflict = FSimpleDelegate::CreateLambda([ConflictCount]()
	{
		++(*ConflictCount);
	});
	PlayerStates[0]->RequestLobbySlot(2, 2, OnConflict);
	TestEqual(TEXT("The losing requester receives one conflict"), *ConflictCount, 1);
	TestTrue(TEXT("Stale request cannot evict the new occupant"), LobbyGameState->GetSlotOccupant(2, 2) == PlayerStates[1]);
	TestTrue(TEXT("Rejected move keeps original seat"), LobbyGameState->GetSlotOccupant(1, 0) == PlayerStates[0]);
	PlayerStates[0]->RequestLobbySlot(1, 0, OnConflict);
	PlayerStates[0]->RequestLobbySlot(2, -1, OnConflict);
	TestEqual(TEXT("Own seat and invalid requests are not conflicts"), *ConflictCount, 1);
	TestTrue(TEXT("Invalid team cannot wrap into a valid ID"),
		LobbyGameMode->TryMoveToLobbySlot(PlayerStates[0], 258, 0) == EArenaLobbySeatResult::Rejected);
	TestTrue(TEXT("Negative row rejected"),
		LobbyGameMode->TryMoveToLobbySlot(PlayerStates[0], 2, -1) == EArenaLobbySeatResult::Rejected);
	TestTrue(TEXT("Fourth row rejected"),
		LobbyGameMode->TryMoveToLobbySlot(PlayerStates[0], 2, 3) == EArenaLobbySeatResult::Rejected);
	PlayerStates[1]->SetIsOnlyASpectator(true);
	TestTrue(TEXT("Spectator cannot take a seat"),
		LobbyGameMode->TryMoveToLobbySlot(PlayerStates[1], 1, 2) == EArenaLobbySeatResult::Rejected);
	TestTrue(TEXT("Spectator cannot trigger a conflict"),
		LobbyGameMode->TryMoveToLobbySlot(PlayerStates[1], 1, 0) == EArenaLobbySeatResult::Rejected);
	PlayerStates[1]->SetIsOnlyASpectator(false);
	PlayerStates[1]->RequestLobbySlot(1, 2);
	TestEqual(TEXT("Guest switches to the requested team"), PlayerStates[1]->GetTeamId(), 1);
	TestTrue(TEXT("Guest takes the requested seat"), LobbyGameState->GetSlotOccupant(1, 2) == PlayerStates[1]);
	TestNull(TEXT("Cross-team move releases old seat"), LobbyGameState->GetSlotOccupant(2, 2));

	APlayerController* LateController = Context.World->SpawnActor<APlayerController>();
	AArenaPlayerState* LatePlayer = Context.World->SpawnActor<AArenaPlayerState>();
	if (TestNotNull(TEXT("Late controller"), LateController) && TestNotNull(TEXT("Late player"), LatePlayer))
	{
		LateController->Player = NewObject<UPlayer>(LateController);
		LateController->PlayerState = LatePlayer;
		LatePlayer->SetOwner(LateController);
		LobbyGameMode->PostLogin(LateController);
		TestTrue(TEXT("Late join fills the first gap on the smaller team"), LobbyGameState->GetSlotOccupant(2, 0) == LatePlayer);
		TestTrue(TEXT("Late join preserves the existing row"), LobbyGameState->GetSlotOccupant(2, 1) == PlayerStates[3]);
		LobbyGameMode->Logout(LateController);
		TestNull(TEXT("Logout immediately frees the new player's seat"), LobbyGameState->GetSlotOccupant(2, 0));
		LobbyGameState->RemovePlayerState(LatePlayer);
	}

	PlayerStates[1]->RequestLobbySlot(2, 0);
	TestEqual(TEXT("Guest switches back"), PlayerStates[1]->GetTeamId(), 2);

	// Verify strict authority + host-identity gating on TryStartGame.
	TestFalse(TEXT("A missing requester cannot start a match"), LobbyGameMode->TryStartGame(nullptr));
	TestFalse(TEXT("Non-host controller rejected by TryStartGame"), LobbyGameMode->TryStartGame(Controllers[1]));
	TestFalse(TEXT("StartGameRequested stays false after guest rejection"), LobbyGameMode->IsStartGameRequested());

	// Verify ServerTravel refusal rolls back StartGameRequested cleanly (does not lock lobby).
	Context.World->NextURL = TEXT("/Game/Maps/BusyPlaceholder");
	TestFalse(TEXT("TryStartGame returns false when world already has pending NextURL"), LobbyGameMode->TryStartGame(Controllers[0]));
	TestFalse(TEXT("StartGameRequested rolled back after refused travel"), LobbyGameMode->IsStartGameRequested());
	Context.World->NextURL.Empty();

	// Verify scoped one-shot team preservation boundaries:
	// (a) Non-lobby / round-restart CopyProperties WITHOUT SetPreserveTeamOnNextTravel does NOT carry stale teams.
	AArenaPlayerState* RoundRestartDestPS = Context.World->SpawnActor<AArenaPlayerState>();
	if (TestNotNull(TEXT("Round restart destination PlayerState spawned"), RoundRestartDestPS))
	{
		PlayerStates[1]->SeamlessTravelTo(RoundRestartDestPS);
		TestEqual(TEXT("Non-lobby SeamlessTravelTo does NOT carry TeamId without explicit handoff flag"),
			RoundRestartDestPS->GetTeamId(), INDEX_NONE);
	}

	// (b) Explicit Lobby->Match handoff copies TeamId once and marks destination preserved.
	AArenaPlayerState* LobbyHandoffDestPS = Context.World->SpawnActor<AArenaPlayerState>();
	if (TestNotNull(TEXT("Lobby handoff destination PlayerState spawned"), LobbyHandoffDestPS))
	{
		PlayerStates[1]->SetPreserveTeamOnNextTravel(true);
		PlayerStates[1]->SeamlessTravelTo(LobbyHandoffDestPS);
		TestEqual(TEXT("Explicit lobby handoff SeamlessTravelTo preserves Team 2"), LobbyHandoffDestPS->GetTeamId(), 2);
	}

	// (c) Verify UArenaTeamCreationComponent using safe automation test hooks (no invalid derived cast).
	UArenaTeamCreationComponent* TeamCreationComp = NewObject<UArenaTeamCreationComponent>(LobbyGameState);
	TeamCreationComp->SetTeamsToCreateForTesting({ 1, 2 });

	// Pre-CopyProperties destination BeginPlay ordering: an unswapped carried-over Lobby PlayerState
	// with SetPreserveTeamOnNextTravel(true) must keep its Team 2 intact until HandleSeamlessTravelPlayer
	// runs CopyProperties (reproduces real listen-server + remote-client seamless travel timing).
	PlayerStates[3]->SetPreserveTeamOnNextTravel(true);
	TeamCreationComp->ChooseTeamForPlayerForTesting(PlayerStates[3]);
	TestEqual(TEXT("Pre-CopyProperties BeginPlay preserves pending lobby Team 2 on unswapped PlayerState"),
		PlayerStates[3]->GetTeamId(), 2);
	TestTrue(TEXT("Pre-CopyProperties BeginPlay retains pending preservation flag until CopyProperties runs"),
		PlayerStates[3]->IsPendingLobbyTeamPreservation());
	AArenaPlayerState* LateClientDestPS = Context.World->SpawnActor<AArenaPlayerState>();
	if (TestNotNull(TEXT("Late client destination PlayerState spawned"), LateClientDestPS))
	{
		PlayerStates[3]->SeamlessTravelTo(LateClientDestPS);
		TestFalse(TEXT("Source PlayerState clears pending preservation flag after CopyProperties"),
			PlayerStates[3]->IsPendingLobbyTeamPreservation());
		TestEqual(TEXT("Late client destination receives preserved Team 2 via CopyProperties"),
			LateClientDestPS->GetTeamId(), 2);
		TeamCreationComp->ChooseTeamForPlayerForTesting(LateClientDestPS);
		TestEqual(TEXT("Late client destination keeps Team 2 in TeamCreationComponent"),
			LateClientDestPS->GetTeamId(), 2);
	}

	// Preserved lobby Team 2 player keeps Team 2 on match entry (and consumes the one-shot flag).
	if (LobbyHandoffDestPS)
	{
		TeamCreationComp->ChooseTeamForPlayerForTesting(LobbyHandoffDestPS);
		TestEqual(TEXT("TeamCreationComponent preserves lobby-handed-off Team 2"), LobbyHandoffDestPS->GetTeamId(), 2);
	}

	// A second call (simulating non-lobby entry / round restart) has no preserved flag and balances normally.
	LobbyGameState->RemovePlayerState(PlayerStates[2]);
	LobbyGameState->RemovePlayerState(PlayerStates[0]);
	if (LobbyHandoffDestPS)
	{
		TeamCreationComp->ChooseTeamForPlayerForTesting(LobbyHandoffDestPS);
		TestEqual(TEXT("After one-shot handoff consumed, TeamCreationComponent re-balances normally"), LobbyHandoffDestPS->GetTeamId(), 1);
	}

	// Spectator is stripped to NoTeam even if flagged preserved.
	AArenaPlayerState* SpectatorPS = Context.World->SpawnActor<AArenaPlayerState>();
	if (TestNotNull(TEXT("Spectator PlayerState spawned"), SpectatorPS))
	{
		SpectatorPS->SetGenericTeamId(IntegerToGenericTeamId(1));
		SpectatorPS->SetPreserveTeamOnNextTravel(true);
		AArenaPlayerState* SpectatorDestPS = Context.World->SpawnActor<AArenaPlayerState>();
		if (TestNotNull(TEXT("Spectator destination spawned"), SpectatorDestPS))
		{
			SpectatorPS->SeamlessTravelTo(SpectatorDestPS);
			SpectatorDestPS->SetIsOnlyASpectator(true);
			TeamCreationComp->ChooseTeamForPlayerForTesting(SpectatorDestPS);
			TestEqual(TEXT("TeamCreationComponent clears team for spectator even if handed off"), SpectatorDestPS->GetTeamId(), INDEX_NONE);
		}
	}

	// Preserved team ID not present in destination TeamsToCreate falls back safely to balanced assignment.
	AArenaPlayerState* UnsupportedTeamPS = Context.World->SpawnActor<AArenaPlayerState>();
	if (TestNotNull(TEXT("Unsupported team PlayerState spawned"), UnsupportedTeamPS))
	{
		UnsupportedTeamPS->SetGenericTeamId(IntegerToGenericTeamId(9));
		UnsupportedTeamPS->SetPreserveTeamOnNextTravel(true);
		AArenaPlayerState* UnsupportedDestPS = Context.World->SpawnActor<AArenaPlayerState>();
		if (TestNotNull(TEXT("Unsupported destination spawned"), UnsupportedDestPS))
		{
			UnsupportedTeamPS->SeamlessTravelTo(UnsupportedDestPS);
			TeamCreationComp->ChooseTeamForPlayerForTesting(UnsupportedDestPS);
			TestTrue(TEXT("Unsupported preserved TeamId falls back into valid TeamsToCreate"),
				UnsupportedDestPS->GetTeamId() == 1 || UnsupportedDestPS->GetTeamId() == 2);
		}
	}

	// Verify Host logout clears HostPlayerState.
	LobbyGameMode->Logout(Controllers[0]);
	TestNull(TEXT("Logout releases the host seat"), LobbyGameState->GetSlotOccupant(1, 0));
	TestTrue(TEXT("A logged-out player cannot reclaim a seat"),
		LobbyGameMode->TryMoveToLobbySlot(PlayerStates[0], 1, 0) == EArenaLobbySeatResult::Rejected);
	TestNull(TEXT("Host logout clears HostPlayerState"), LobbyGameState->GetHostPlayerState());
	TestFalse(TEXT("A former host cannot start after logout"), LobbyGameMode->TryStartGame(Controllers[0]));
	LobbyGameMode->StartGame();
	TestFalse(TEXT("Legacy Blueprint start requires a current host"), LobbyGameMode->IsStartGameRequested());

	LobbyGameState->OnLobbyStateChanged.Remove(StateChangedHandle);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyWidgetLifecycleAndVisualsTest, "Arena.UI.Lobby.LifecycleAndVisuals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbyWidgetLifecycleAndVisualsTest::RunTest(const FString& Parameters)
{
	ArenaLobbyTests::FLobbyTestContext Context;
	if (!TestTrue(TEXT("Test context initialized with real B_LobbyGameMode"), Context.Initialize()))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	// 1. Verify redirector chain, shared controls, DT_LobbyActions, and removal of obsolete W_LobbyFooterPrompt.
	UClass* DirectLobbyClass = LoadClass<UArenaLobbyWidget>(nullptr, TEXT("/Game/UI/Menu/Lobby/W_LobbyPlayerList.W_LobbyPlayerList_C"));
	UClass* RedirectedLobbyClass = LoadClass<UArenaLobbyWidget>(nullptr, TEXT("/Game/UI/Scoreboard/W_LobbyPlayerList.W_LobbyPlayerList_C"));
	if (!TestNotNull(TEXT("Direct W_LobbyPlayerList loads as UArenaLobbyWidget"), DirectLobbyClass)
		|| !TestNotNull(TEXT("Redirected /Game/UI/Scoreboard/W_LobbyPlayerList loads as UArenaLobbyWidget"), RedirectedLobbyClass))
	{
		return false;
	}
	TestEqual(TEXT("Scoreboard redirector resolves to Menu/Lobby W_LobbyPlayerList"), RedirectedLobbyClass, DirectLobbyClass);

	UDataTable* LobbyActionsDT = LoadObject<UDataTable>(nullptr, TEXT("/Game/UI/Menu/Lobby/DT_LobbyActions.DT_LobbyActions"));
	if (TestNotNull(TEXT("DT_LobbyActions loads"), LobbyActionsDT))
	{
		const TArray<FName> RowNames = LobbyActionsDT->GetRowNames();
		TestTrue(TEXT("DT_LobbyActions contains LobbyControls"), RowNames.Contains(FName(TEXT("LobbyControls"))));
		TestTrue(TEXT("DT_LobbyActions contains LobbyLeave"), RowNames.Contains(FName(TEXT("LobbyLeave"))));
		TestTrue(TEXT("DT_LobbyActions contains LobbyCloseControls"), RowNames.Contains(FName(TEXT("LobbyCloseControls"))));
	}

	UClass* BoundActionButtonClass = LoadClass<UArenaBoundActionButton>(nullptr, TEXT("/Game/UI/Foundation/Widgets/BottomBar/W_BoundActionButton.W_BoundActionButton_C"));
	TestNotNull(TEXT("Shared W_BoundActionButton loads as UArenaBoundActionButton"), BoundActionButtonClass);
	TestNotNull(TEXT("W_LobbyPlayerSlot loads"), LoadClass<UArenaLobbySlotWidget>(nullptr, TEXT("/Game/UI/Menu/Lobby/W_LobbyPlayerSlot.W_LobbyPlayerSlot_C")));
	TestFalse(TEXT("Obsolete W_LobbyFooterPrompt asset has been removed"),
		FPackageName::DoesPackageExist(TEXT("/Game/UI/Menu/Lobby/W_LobbyFooterPrompt")));

	TestNotNull(TEXT("M_UI_LobbyB2_Background loads"), LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/UI/Menu/Lobby/Materials/M_UI_LobbyB2_Background.M_UI_LobbyB2_Background")));
	TestNotNull(TEXT("M_UI_LobbyB2_ReactorDial loads"), LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/UI/Menu/Lobby/Materials/M_UI_LobbyB2_ReactorDial.M_UI_LobbyB2_ReactorDial")));
	TestNotNull(TEXT("M_UI_LobbyB2_SlotCard loads"), LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/UI/Menu/Lobby/Materials/M_UI_LobbyB2_SlotCard.M_UI_LobbyB2_SlotCard")));
	TestNotNull(TEXT("M_UI_LobbyB2_Conduit loads"), LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/UI/Menu/Lobby/Materials/M_UI_LobbyB2_Conduit.M_UI_LobbyB2_Conduit")));
	TestNotNull(TEXT("M_UI_LobbyB2_Icons loads"), LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/UI/Menu/Lobby/Materials/M_UI_LobbyB2_Icons.M_UI_LobbyB2_Icons")));

	// 2. Populate authoritative lobby state with real B_LobbyGameMode & AArenaLobbyGameState.
	AArenaLobbyGameMode* LobbyGameMode = Context.World->GetAuthGameMode<AArenaLobbyGameMode>();
	AArenaLobbyGameState* LobbyGameState = Context.World->GetGameState<AArenaLobbyGameState>();
	if (!TestNotNull(TEXT("World has valid AArenaLobbyGameMode"), LobbyGameMode)
		|| !TestNotNull(TEXT("World has valid AArenaLobbyGameState"), LobbyGameState))
	{
		return false;
	}
	LobbyGameState->SetMaxPlayerCount(6);

	// Remove the default unnamed PlayerState auto-created when spawning the local PlayerController.
	if (APlayerState* DefaultPS = Context.PlayerController->PlayerState)
	{
		LobbyGameState->RemovePlayerState(DefaultPS);
		Context.PlayerController->PlayerState = nullptr;
	}

	AArenaPlayerState* HostPS = ArenaLobbyTests::SpawnLobbyPlayer(Context.World, LobbyGameState, TEXT("Vesper"), 1, 5, 1);
	AArenaPlayerState* AllyPS = ArenaLobbyTests::SpawnLobbyPlayer(Context.World, LobbyGameState, TEXT("Riven_K"), 1, 8, 2);
	AArenaPlayerState* LongHighPingPS = ArenaLobbyTests::SpawnLobbyPlayer(
		Context.World, LobbyGameState, TEXT("KITE_07_NightRunner_Experimental_X12"), 2, 47, 3);
	AArenaPlayerState* GuestPS = ArenaLobbyTests::SpawnLobbyPlayer(Context.World, LobbyGameState, TEXT("Sable"), 2, 6, 4);

	if (!HostPS || !AllyPS || !LongHighPingPS || !GuestPS)
	{
		AddError(TEXT("Failed to spawn test PlayerStates"));
		return false;
	}

	LobbyGameState->SetHostPlayerState(HostPS);
	Context.PlayerController->PlayerState = HostPS;
	HostPS->SetOwner(Context.PlayerController);

	UArenaLobbyWidget* LobbyWidget = CreateWidget<UArenaLobbyWidget>(Context.PlayerController, RedirectedLobbyClass);
	if (!TestNotNull(TEXT("W_LobbyPlayerList created"), LobbyWidget))
	{
		return false;
	}

	const TOptional<FUIInputConfig> InputConfig = LobbyWidget->GetDesiredInputConfig();
	TestTrue(TEXT("Lobby widget provides Menu input config"),
		InputConfig.IsSet() && InputConfig->GetInputMode() == ECommonInputMode::Menu);

	TSharedRef<SWidget> KeepAliveSlate = LobbyWidget->TakeWidget();
	LobbyWidget->ActivateWidget();
	ArenaLobbyTests::FlushActionBarTick();

	// 3. Verify shared controls mounted and zero legacy custom footer/tab widgets remain.
	TestNull(TEXT("Legacy ControlsButton removed from W_LobbyPlayerList"), LobbyWidget->GetWidgetFromName(TEXT("ControlsButton")));
	TestNull(TEXT("Legacy LeaveLobbyButton removed from W_LobbyPlayerList"), LobbyWidget->GetWidgetFromName(TEXT("LeaveLobbyButton")));
	TestNull(TEXT("Legacy ControlsKeyboardTabButton removed from W_LobbyPlayerList"), LobbyWidget->GetWidgetFromName(TEXT("ControlsKeyboardTabButton")));
	TestNull(TEXT("Legacy ControlsGamepadTabButton removed from W_LobbyPlayerList"), LobbyWidget->GetWidgetFromName(TEXT("ControlsGamepadTabButton")));

	UCommonBoundActionBar* ActionBar = LobbyWidget->ResolveCommonBoundActionBar();
	UArenaTabListWidgetBase* ControlsTabList = Cast<UArenaTabListWidgetBase>(LobbyWidget->GetWidgetFromName(TEXT("ControlsTabList")));
	UWidget* StartGameButtonBox = LobbyWidget->GetWidgetFromName(TEXT("StartGameButtonBox"));
	UArenaMenuNavButton* StartGameButton = Cast<UArenaMenuNavButton>(LobbyWidget->GetWidgetFromName(TEXT("StartGameButton")));
	UWidget* GuestWaitRow = LobbyWidget->GetWidgetFromName(TEXT("GuestWaitRow"));
	UImage* ReactorDialImage = Cast<UImage>(LobbyWidget->GetWidgetFromName(TEXT("ReactorDialImage")));
	UArenaLobbySlotWidget* Team2Slot0 = Cast<UArenaLobbySlotWidget>(LobbyWidget->GetWidgetFromName(TEXT("Team2Slot0")));
	UWidget* ControlsOverlay = LobbyWidget->GetWidgetFromName(TEXT("ControlsOverlay"));
	UArenaMenuNavButton* ControlsBackButton = Cast<UArenaMenuNavButton>(LobbyWidget->GetWidgetFromName(TEXT("ControlsBackButton")));

	TestNotNull(TEXT("Shared UCommonBoundActionBar resolved inside W_BottomActionBar"), ActionBar);
	TestNotNull(TEXT("Shared ControlsTabList (W_HorizontalTabList) exists"), ControlsTabList);
	TestNotNull(TEXT("StartGameButtonBox exists"), StartGameButtonBox);
	TestNotNull(TEXT("StartGameButton exists"), StartGameButton);
	TestNotNull(TEXT("GuestWaitRow exists"), GuestWaitRow);
	TestNotNull(TEXT("ReactorDialImage exists"), ReactorDialImage);
	TestNotNull(TEXT("Team2Slot0 exists"), Team2Slot0);
	TestNotNull(TEXT("ControlsOverlay exists"), ControlsOverlay);
	TestNotNull(TEXT("ControlsBackButton exists"), ControlsBackButton);

	const FArenaSharedPalette SharedPalette = UArenaUIColorLibrary::GetSharedPalette();
	const FLinearColor Team1Primary = UArenaUIColorLibrary::GetTeamColor(1, EArenaFactionColorRole::Primary);
	const FLinearColor Team2Primary = UArenaUIColorLibrary::GetTeamColor(2, EArenaFactionColorRole::Primary);

	// Verify W_BottomActionBar actually generated clickable W_BoundActionButton entries for Controls & Leave Lobby.
	UArenaBoundActionButton* BoundControlsBtn = ArenaLobbyTests::FindBoundActionButton(ActionBar, FName(TEXT("LobbyControls")));
	UArenaBoundActionButton* BoundLeaveBtn = ArenaLobbyTests::FindBoundActionButton(ActionBar, FName(TEXT("LobbyLeave")));
	TestNotNull(TEXT("W_BottomActionBar generated LobbyControls W_BoundActionButton"), BoundControlsBtn);
	TestNotNull(TEXT("W_BottomActionBar generated LobbyLeave W_BoundActionButton"), BoundLeaveBtn);
	if (ActionBar)
	{
		TestEqual(TEXT("W_BottomActionBar shows exactly 2 actions in main lobby"), ActionBar->GetAllEntries().Num(), 2);
	}
	if (BoundControlsBtn)
	{
		TestFalse(TEXT("LobbyControls action button is non-destructive"), BoundControlsBtn->GetIsDestructive());
		if (UTextBlock* Label = Cast<UTextBlock>(BoundControlsBtn->GetWidgetFromName(TEXT("Text_ActionName"))))
		{
			TestTrue(TEXT("LobbyControls label uses Shared.Text"),
				ArenaLobbyTests::CheckColorClose(Label->GetColorAndOpacity().GetSpecifiedColor(), SharedPalette.Text));
		}
	}
	if (BoundLeaveBtn)
	{
		TestTrue(TEXT("LobbyLeave action button is marked destructive"), BoundLeaveBtn->GetIsDestructive());
		if (UTextBlock* Label = Cast<UTextBlock>(BoundLeaveBtn->GetWidgetFromName(TEXT("Text_ActionName"))))
		{
			TestTrue(TEXT("LobbyLeave label uses Shared.Critical"),
				ArenaLobbyTests::CheckColorClose(Label->GetColorAndOpacity().GetSpecifiedColor(), SharedPalette.Critical));
		}
		if (UImage* HoverPrompt = Cast<UImage>(BoundLeaveBtn->GetWidgetFromName(TEXT("HoverPromptImage"))))
		{
			if (UMaterialInstanceDynamic* Mid = HoverPrompt->GetDynamicMaterial())
			{
				FLinearColor ColorLeft = FLinearColor::Black;
				FLinearColor ColorRight = FLinearColor::Black;
				Mid->GetVectorParameterValue(TEXT("Team1Color"), ColorLeft);
				Mid->GetVectorParameterValue(TEXT("Team2Color"), ColorRight);
				TestTrue(TEXT("LobbyLeave hover left filament uses Shared.Critical"), ArenaLobbyTests::CheckColorClose(ColorLeft, SharedPalette.Critical));
				TestTrue(TEXT("LobbyLeave hover right filament uses Shared.Critical"), ArenaLobbyTests::CheckColorClose(ColorRight, SharedPalette.Critical));
			}
		}
	}

	// Verify Host snapshot & palette.
	const FArenaLobbySnapshot& HostSnap = LobbyWidget->GetLobbySnapshot();
	TestFalse(TEXT("W_LobbyPlayerList configures FrontEndMapReference"), LobbyWidget->FrontEndMapReference.IsNull());
	TestEqual(TEXT("TotalPlayers is 4"), HostSnap.TotalPlayers, 4);
	TestEqual(TEXT("Team1Count is 2"), HostSnap.Team1Count, 2);
	TestEqual(TEXT("Team2Count is 2"), HostSnap.Team2Count, 2);
	TestTrue(TEXT("Local player is Host"), HostSnap.bLocalPlayerIsHost);
	if (StartGameButton)
	{
		TestFalse(TEXT("The host waits for guests to ready up"), StartGameButton->IsInteractionEnabled());
		TestFalse(TEXT("Navigation skips an unavailable start button"), StartGameButton->GetIsFocusable());
		TestFalse(TEXT("Waiting host cannot click Start"), ArenaLobbyTests::InvokeCommonButtonClick(StartGameButton));
		TestEqual(TEXT("Focus skips the disabled start button"), LobbyWidget->GetDesiredFocusTarget(), Cast<UWidget>(BoundControlsBtn));
		UClass* StandardButton = LoadClass<UArenaMenuNavButton>(nullptr,
			TEXT("/Game/UI/Foundation/BasicUMG/Buttons/W_ArenaMenuNavBlade.W_ArenaMenuNavBlade_C"));
		TestTrue(TEXT("Lobby action derives from the standard button"),
			StandardButton && StartGameButton->GetClass() != StandardButton && StartGameButton->IsA(StandardButton));
	}
	if (ReactorDialImage)
	{
		if (UMaterialInstanceDynamic* DialMID = ReactorDialImage->GetDynamicMaterial())
		{
			float Team1Lit = 0.0f;
			float Team2Lit = 0.0f;
			FLinearColor DialTeam1Color = FLinearColor::Black;
			FLinearColor DialTeam2Color = FLinearColor::Black;
			DialMID->GetScalarParameterValue(TEXT("Team1Count"), Team1Lit);
			DialMID->GetScalarParameterValue(TEXT("Team2Count"), Team2Lit);
			DialMID->GetVectorParameterValue(TEXT("Team1Primary"), DialTeam1Color);
			DialMID->GetVectorParameterValue(TEXT("Team2Primary"), DialTeam2Color);
			TestTrue(TEXT("ReactorDial Team1Count == 2"), FMath::IsNearlyEqual(Team1Lit, 2.0f, 0.01f));
			TestTrue(TEXT("ReactorDial Team2Count == 2"), FMath::IsNearlyEqual(Team2Lit, 2.0f, 0.01f));
			TestTrue(TEXT("ReactorDial Team1Primary matches palette"), ArenaLobbyTests::CheckColorClose(DialTeam1Color, Team1Primary));
			TestTrue(TEXT("ReactorDial Team2Primary matches palette"), ArenaLobbyTests::CheckColorClose(DialTeam2Color, Team2Primary));
		}
	}
	if (Team2Slot0)
	{
		if (UTextBlock* PingValueText = Cast<UTextBlock>(Team2Slot0->GetWidgetFromName(TEXT("PingValueText"))))
		{
			TestTrue(TEXT("High latency ping text uses Shared.Critical"),
				ArenaLobbyTests::CheckColorClose(PingValueText->GetColorAndOpacity().GetSpecifiedColor(), SharedPalette.Critical));
		}
	}

	auto* OrangeCount = Cast<UTextBlock>(LobbyWidget->GetWidgetFromName(TEXT("CenterTeam1CountText")));
	auto* CyanCount = Cast<UTextBlock>(LobbyWidget->GetWidgetFromName(TEXT("CenterTeam2CountText")));
	auto* Versus = Cast<UTextBlock>(LobbyWidget->GetWidgetFromName(TEXT("VsText")));
	TestNotNull(TEXT("Center matchup has the orange count"), OrangeCount);
	TestNotNull(TEXT("Center matchup has the cyan count"), CyanCount);
	TestNotNull(TEXT("Center matchup has a VS label"), Versus);
	auto CheckMatchup = [this, OrangeCount, CyanCount](int32 Orange, int32 Cyan)
	{
		if (OrangeCount && CyanCount)
		{
			TestEqual(TEXT("Left number tracks orange seats"), OrangeCount->GetText().ToString(), FText::AsNumber(Orange).ToString());
			TestEqual(TEXT("Right number tracks cyan seats"), CyanCount->GetText().ToString(), FText::AsNumber(Cyan).ToString());
		}
	};
	CheckMatchup(2, 2);
	if (OrangeCount && CyanCount)
	{
		TestTrue(TEXT("Orange number uses the team palette"),
			ArenaLobbyTests::CheckColorClose(OrangeCount->GetColorAndOpacity().GetSpecifiedColor(), Team1Primary));
		TestTrue(TEXT("Cyan number uses the team palette"),
			ArenaLobbyTests::CheckColorClose(CyanCount->GetColorAndOpacity().GetSpecifiedColor(), Team2Primary));
	}

	UWidgetAnimation* ConflictAnimation = ArenaLobbyTests::FindAnimation(LobbyWidget, TEXT("SlotTaken"));
	if (TestNotNull(TEXT("The lobby has a seat conflict animation"), ConflictAnimation))
	{
		bool bAnimatesStatus = false;
		for (const FWidgetAnimationBinding& Binding : ConflictAnimation->GetBindings())
		{
			bAnimatesStatus |= Binding.WidgetName == TEXT("StatusText");
			TestFalse(TEXT("Feedback leaves the player count and VS visible"),
				Binding.WidgetName == TEXT("CenterCountRow") || Binding.WidgetName == TEXT("PlayersCaptionText")
				|| Binding.WidgetName == TEXT("VsRow"));
		}
		TestTrue(TEXT("Conflict feedback temporarily replaces the lobby status"), bAnimatesStatus);
	}
	UWidget* ConflictLayer = LobbyWidget->GetWidgetFromName(TEXT("SlotConflictLayer"));
	if (TestNotNull(TEXT("Seat conflict overlay exists"), ConflictLayer))
	{
		TestTrue(TEXT("Feedback cannot intercept seat clicks"), ConflictLayer->GetVisibility() == ESlateVisibility::HitTestInvisible);
		TestTrue(TEXT("Feedback starts hidden"), FMath::IsNearlyZero(ConflictLayer->GetRenderOpacity()));
	}

	UWidget* Caption = LobbyWidget->GetWidgetFromName(TEXT("PlayersCaptionText"));
	UWidget* Status = LobbyWidget->GetWidgetFromName(TEXT("StatusText"));
	TestNotNull(TEXT("Player count caption exists"), Caption);
	TestNotNull(TEXT("Lobby status exists"), Status);
	auto CheckLayout = [this, LobbyWidget, ConflictLayer, Caption, Status, OrangeCount, CyanCount, Versus](
		const FString& FileName, const FVector2D& Size)
	{
		ArenaLobbyTests::CapturePreviewIfRendering(LobbyWidget, FileName, Size);
		if (FApp::CanEverRender() && OrangeCount && CyanCount && Versus)
		{
			const FGeometry& Left = OrangeCount->GetCachedGeometry();
			const FGeometry& Right = CyanCount->GetCachedGeometry();
			const FGeometry& Center = Versus->GetCachedGeometry();
			TestTrue(FString::Printf(TEXT("Team counts flank VS at %s"), *Size.ToString()),
				Left.LocalToAbsolute(Left.GetLocalSize()).X < Center.LocalToAbsolute(FVector2D::ZeroVector).X
				&& Right.LocalToAbsolute(FVector2D::ZeroVector).X > Center.LocalToAbsolute(Center.GetLocalSize()).X);
		}
		if (FApp::CanEverRender() && ConflictLayer && Caption && Status)
		{
			const FGeometry& Banner = ConflictLayer->GetCachedGeometry();
			const FGeometry& CaptionBox = Caption->GetCachedGeometry();
			const FVector2D TopLeft = Banner.LocalToAbsolute(FVector2D::ZeroVector);
			const FVector2D BottomRight = Banner.LocalToAbsolute(Banner.GetLocalSize());
			TestTrue(FString::Printf(TEXT("Conflict banner horizontally centered at %s"), *Size.ToString()),
				FMath::IsNearlyEqual((TopLeft.X + BottomRight.X) * 0.5, Size.X * 0.5, 1.0));
			TestTrue(FString::Printf(TEXT("Conflict banner below the player count at %s"), *Size.ToString()),
				TopLeft.Y > CaptionBox.LocalToAbsolute(CaptionBox.GetLocalSize()).Y);
			const FGeometry& StatusBox = Status->GetCachedGeometry();
			const FVector2D StatusCenter = StatusBox.LocalToAbsolute(StatusBox.GetLocalSize() * 0.5);
			TestTrue(FString::Printf(TEXT("Conflict banner occupies the status line at %s"), *Size.ToString()),
				StatusCenter.Equals((TopLeft + BottomRight) * 0.5, 1.0));
		}
	};
	CheckLayout(TEXT("Lobby_4P_Host_1080p.png"), FVector2D(1920.0f, 1080.0f));
	CheckLayout(TEXT("Lobby_4P_Host_720p.png"), FVector2D(1280.0f, 720.0f));
	CheckLayout(TEXT("Lobby_4P_Host_2560x1080.png"), FVector2D(2560.0f, 1080.0f));

	UArenaLobbySlotWidget* FirstOrange = Cast<UArenaLobbySlotWidget>(LobbyWidget->GetWidgetFromName(TEXT("Team1Slot0")));
	UArenaLobbySlotWidget* LastOrange = Cast<UArenaLobbySlotWidget>(LobbyWidget->GetWidgetFromName(TEXT("Team1Slot2")));
	UArenaLobbySlotWidget* LastCyan = Cast<UArenaLobbySlotWidget>(LobbyWidget->GetWidgetFromName(TEXT("Team2Slot2")));
	if (TestNotNull(TEXT("First orange row exists"), FirstOrange) && TestNotNull(TEXT("Last orange row exists"), LastOrange)
		&& TestNotNull(TEXT("Last cyan row exists"), LastCyan))
	{
		TestFalse(TEXT("Occupied rows are not actionable"), FirstOrange->IsInteractionEnabled());
		TestFalse(TEXT("Initial roster does not replay player arrival"), FirstOrange->IsAnyAnimationPlaying());
		UWidget* HostBadge = FirstOrange->GetWidgetFromName(TEXT("HostBadge"));
		UWidget* HostReady = FirstOrange->GetWidgetFromName(TEXT("ReadyBadge"));
		TestTrue(TEXT("The host only has a role badge"), HostBadge && HostBadge->IsVisible()
			&& HostReady && !HostReady->IsVisible() && !FirstOrange->GetSlotSnapshot().bIsGuest);
		HostPS->SetCompressedPing(9);
		LobbyWidget->RefreshLobbySnapshot(false);
		TestFalse(TEXT("Ping refresh does not animate an unchanged seat"), FirstOrange->IsAnyAnimationPlaying());
		TestTrue(TEXT("Open row accepts mouse and focus"), LastOrange->IsInteractionEnabled() && LastOrange->GetIsFocusable());
		TestTrue(TEXT("Click last orange row"), ArenaLobbyTests::InvokeCommonButtonClick(LastOrange));
		LobbyWidget->RefreshLobbySnapshot(false);
		TestTrue(TEXT("Source row exits downward"), ArenaLobbyTests::IsPlayingSeatAnimation(FirstOrange, TEXT("ExitDown")));
		TestTrue(TEXT("Destination enters from above"), ArenaLobbyTests::IsPlayingSeatAnimation(LastOrange, TEXT("EnterFromAbove")));
		UWidget* DepartingLayer = FirstOrange->GetWidgetFromName(TEXT("OccupiedLayer"));
		UWidget* ArrivingLayer = LastOrange->GetWidgetFromName(TEXT("OccupiedLayer"));
		if (TestNotNull(TEXT("Source identity layer exists"), DepartingLayer) && TestNotNull(TEXT("Destination identity layer exists"), ArrivingLayer))
		{
			TestEqual(TEXT("Source retains the player for the exit"), DepartingLayer->GetRenderOpacity(), 1.0f);
			TestEqual(TEXT("Destination does not flash before the entrance"), ArrivingLayer->GetRenderOpacity(), 0.0f);
		}
		TestTrue(TEXT("Host stays in row three after refresh"), LastOrange->GetSlotSnapshot().bIsHost && LastOrange->GetSlotSnapshot().bIsLocalPlayer);
		TestTrue(TEXT("Old row opens without compacting allies"), FirstOrange->IsInteractionEnabled()
			&& LobbyWidget->GetLobbySnapshot().Team1Slots[1].PlayerState.Get() == AllyPS);
		TestTrue(TEXT("Click across to cyan"), ArenaLobbyTests::InvokeCommonButtonClick(LastCyan));
		if (ConflictAnimation)
		{
			TestFalse(TEXT("Successful moves do not show a conflict"), LobbyWidget->IsAnimationPlaying(ConflictAnimation));
		}
		TestTrue(TEXT("Transfer leaves orange"), ArenaLobbyTests::IsPlayingSeatAnimation(LastOrange, TEXT("TransferFromOrange")));
		if (ArrivingLayer)
		{
			TestEqual(TEXT("Retargeting before arrival never flashes the skipped player"), ArrivingLayer->GetRenderOpacity(), 0.0f);
		}
		TestTrue(TEXT("Transfer reaches cyan"), ArenaLobbyTests::IsPlayingSeatAnimation(LastCyan, TEXT("TransferToCyan")));
		TestEqual(TEXT("Cross-team click changes authoritative team"), HostPS->GetTeamId(), 2);
		TestEqual(TEXT("Cyan fills all three seats"), LobbyWidget->GetLobbySnapshot().Team2Count, 3);
		CheckMatchup(1, 3);
		TestEqual(TEXT("Total unchanged"), LobbyWidget->GetLobbySnapshot().TotalPlayers, 4);
		TestTrue(TEXT("Host identity follows the player"), LastCyan->GetSlotSnapshot().bIsHost && LobbyWidget->GetLobbySnapshot().bLocalPlayerIsHost);
		TestTrue(TEXT("Move back to first orange row"), ArenaLobbyTests::InvokeCommonButtonClick(FirstOrange));
		TestTrue(TEXT("Retargeting uses the latest team"), ArenaLobbyTests::IsPlayingSeatAnimation(FirstOrange, TEXT("TransferToOrange")));
		LobbyWidget->RefreshLobbySnapshot(true);
		TestFalse(TEXT("Resync cancels movement"), ArenaLobbyTests::IsPlayingSeatAnimation(FirstOrange, TEXT("TransferToOrange")));
		if (DepartingLayer && ArrivingLayer)
		{
			TestEqual(TEXT("Resync restores the current identity"), DepartingLayer->GetRenderOpacity(), 1.0f);
			TestEqual(TEXT("Resync clears the previous identity"), ArrivingLayer->GetRenderOpacity(), 0.0f);
			TestTrue(TEXT("Resync centers the identity"), DepartingLayer->GetRenderTransform().Translation.IsNearlyZero());
		}
	}

	// 4. Verify Guest perspective, safe non-destructive focus, and REAL permission rejection against valid AArenaLobbyGameMode.
	Context.PlayerController->PlayerState = GuestPS;
	GuestPS->SetOwner(Context.PlayerController);
	LobbyWidget->RefreshLobbySnapshot(false);
	TestFalse(TEXT("Guest snapshot reports bLocalPlayerIsHost == false"), LobbyWidget->GetLobbySnapshot().bLocalPlayerIsHost);
	TestTrue(TEXT("An unready guest sees no open slot count"), LobbyWidget->GetLobbySnapshot().StatusText.IsEmpty());
	if (StartGameButtonBox)
	{
		TestTrue(TEXT("Guests see the shared action button"), StartGameButtonBox->IsVisible());
	}
	if (GuestWaitRow)
	{
		TestEqual(TEXT("Guest action replaces waiting row"), GuestWaitRow->GetVisibility(), ESlateVisibility::Collapsed);
	}
	if (BoundControlsBtn)
	{
		TestTrue(TEXT("Guest Controls action accepts keyboard focus"), BoundControlsBtn->GetIsFocusable());
		TestEqual(TEXT("Guest default focus lands on Ready"),
			LobbyWidget->GetDesiredFocusTarget(), Cast<UWidget>(StartGameButton));
	}
	LobbyWidget->RequestStartGame();
	TestFalse(TEXT("Guest RequestStartGame rejected by host identity check (real AArenaLobbyGameMode present)"),
		LobbyWidget->GetLobbySnapshot().bIsStartingMatch || LobbyGameMode->IsStartGameRequested());
	ArenaLobbyTests::CapturePreviewIfRendering(LobbyWidget, TEXT("Lobby_4P_Guest_1080p.png"), FVector2D(1920.0f, 1080.0f));
	if (StartGameButton)
	{
		UTextBlock* Title = Cast<UTextBlock>(StartGameButton->GetWidgetFromName(TEXT("TitleText")));
		UWidgetAnimation* Transition = ArenaLobbyTests::FindAnimation(StartGameButton, TEXT("ActionStateChanged"));
		TestNotNull(TEXT("Ready button inherits a title"), Title);
		TestNotNull(TEXT("Ready button has a transition"), Transition);
		UWidgetAnimation* Burst = ArenaLobbyTests::FindAnimation(LobbyWidget, TEXT("ReadyBurst"));
		UImage* BurstImage = Cast<UImage>(LobbyWidget->GetWidgetFromName(TEXT("ReadyBurstImage")));
		if (!TestNotNull(TEXT("The lobby has a ready confirmation"), Burst)
			|| !TestNotNull(TEXT("The lobby has a ready effect layer"), BurstImage))
		{
			return false;
		}
		TestEqual(TEXT("The effect lets pointer events reach the button"), BurstImage->GetVisibility(), ESlateVisibility::HitTestInvisible);
		TestFalse(TEXT("Becoming a guest does not confirm readiness"), LobbyWidget->IsAnimationPlaying(Burst));
		UArenaLobbySlotWidget* GuestRow = Cast<UArenaLobbySlotWidget>(LobbyWidget->GetWidgetFromName(TEXT("Team2Slot1")));
		if (!TestNotNull(TEXT("Guest seat exists"), GuestRow))
		{
			return false;
		}
		TestNull(TEXT("Guest status no longer uses a check or cross"), GuestRow->GetWidgetFromName(TEXT("ReadyIcon")));
		UWidgetAnimation* Sweep = ArenaLobbyTests::FindAnimation(GuestRow, TEXT("ReadySweep"));
		UTextBlock* ReadyLabel = Cast<UTextBlock>(GuestRow->GetWidgetFromName(TEXT("ReadyLabel")));
		if (!TestNotNull(TEXT("The row has a readiness sweep"), Sweep) || !TestNotNull(TEXT("Guest label exists"), ReadyLabel))
		{
			return false;
		}
		TestTrue(TEXT("Guest starts with the unready label"), ArenaLobbyTests::ShowsGuestStatus(GuestRow, false));
		TestTrue(TEXT("Unready label uses shared text"), ArenaLobbyTests::CheckColorClose(
			ReadyLabel->GetColorAndOpacity().GetSpecifiedColor(), SharedPalette.Text));
		TestFalse(TEXT("Initial sync does not sweep"), GuestRow->IsAnimationPlaying(Sweep));
		TestEqual(TEXT("The card starts at rest"), ArenaLobbyTests::GetCardScalar(GuestRow, TEXT("ReadyPhase")), 0.0f);
		const FStructProperty* ClickSound = FindFProperty<FStructProperty>(StartGameButton->GetClass(), TEXT("ClickedSlateSoundOverride"));
		TestTrue(TEXT("No inherited click sound on the guest action"), ClickSound
			&& !ClickSound->ContainerPtrToValuePtr<FSlateSound>(StartGameButton)->GetResourceObject());

		// The server silently rejects a request while a travel URL is pending.
		{
			TGuardValue<uint64> RestoreFrame(GFrameCounter, GFrameCounter);
			++GFrameCounter;
			Context.World->GetTimerManager().Tick(0.0f);
			Context.World->NextURL = TEXT("/Game/Maps/BusyPlaceholder");
			TestTrue(TEXT("Submit before server rejection"), ArenaLobbyTests::InvokeCommonButtonClick(StartGameButton));
			Context.World->NextURL.Empty();
			LobbyWidget->RefreshLobbySnapshot(false);
			TestTrue(TEXT("Polling preserves the pending lock"), StartGameButton->GetIsBusy());
			TestFalse(TEXT("Blocked during retry delay"), ArenaLobbyTests::InvokeCommonButtonClick(StartGameButton));
			TestTrue(TEXT("Rejected request leaves the label unchanged"), !GuestRow->GetSlotSnapshot().bIsReady
				&& ArenaLobbyTests::ShowsGuestStatus(GuestRow, false));
			TestFalse(TEXT("Rejection does not start a sweep"), GuestRow->IsAnimationPlaying(Sweep));
			TestFalse(TEXT("No confirmation on a rejected request"), LobbyWidget->IsAnimationPlaying(Burst));
			++GFrameCounter;
			Context.World->GetTimerManager().Tick(3.5f);
			TestFalse(TEXT("Timeout clears the busy state"), StartGameButton->GetIsBusy());
			// Advancing the timer alone leaves the rejected click playing in Slate.
			StartGameButton->StopAnimation(Transition);
			StartGameButton->FlushAnimations();
		}
		TestTrue(TEXT("Guest can click Ready"), ArenaLobbyTests::InvokeCommonButtonClick(StartGameButton));
		TestTrue(TEXT("The local confirmation starts with the accepted request"), LobbyWidget->IsAnimationPlaying(Burst));
		TestTrue(TEXT("Confirmation switches the label immediately"), ArenaLobbyTests::ShowsGuestStatus(GuestRow, true));
		TestTrue(TEXT("Confirmation starts a forward sweep"), GuestRow->IsAnimationPlaying(Sweep)
			&& GuestRow->IsAnimationPlayingForward(Sweep));
		TestTrue(TEXT("Ready label uses the guest team highlight"), ArenaLobbyTests::CheckColorClose(
			ReadyLabel->GetColorAndOpacity().GetSpecifiedColor(), UArenaUIColorLibrary::GetTeamColor(2, EArenaFactionColorRole::Highlight)));
		TestFalse(TEXT("Another guest does not sweep"), Team2Slot0 && Team2Slot0->IsAnimationPlaying(Sweep));
		TestTrue(TEXT("The other guest stays unready"), ArenaLobbyTests::ShowsGuestStatus(Team2Slot0, false));
		TestTrue(TEXT("Guest readiness reaches the server"), LobbyGameState->IsPlayerReady(GuestPS));
		TestTrue(TEXT("Local snapshot follows confirmed readiness"), LobbyWidget->GetLobbySnapshot().bLocalPlayerReady);
		TestFalse(TEXT("Ready feedback is still shown"), LobbyWidget->GetLobbySnapshot().StatusText.IsEmpty());
		if (Title)
		{
			TestEqual(TEXT("Ready action becomes Cancel Ready"), Title->GetText().ToString(),
				NSLOCTEXT("ArenaLobbyWidget", "CancelReadyLabel", "CANCEL READY").ToString());
		}
		if (Transition)
		{
			TestTrue(TEXT("Ready click animates"), StartGameButton->IsAnimationPlaying(Transition));
			StartGameButton->StopAnimation(Transition);
			StartGameButton->FlushAnimations();
			LobbyWidget->RefreshLobbySnapshot(false);
			TestFalse(TEXT("Polling does not replay a transition"), StartGameButton->IsAnimationPlaying(Transition));
		}
		TestTrue(TEXT("A confirmed guest can immediately cancel"), StartGameButton->IsInteractionEnabled() && !StartGameButton->GetIsBusy());
		FTextLocalizationManager& Localization = FTextLocalizationManager::Get();
		if (!Localization.IsGameLocalizationPreviewEnabled() && Title)
		{
			Localization.EnableGameLocalizationPreview(TEXT("zh-Hans"));
			Localization.WaitForAsyncTasks();
			TestTrue(TEXT("Changing language updates the ready label"), ArenaLobbyTests::ShowsGuestStatus(GuestRow, true));
			TestEqual(TEXT("Ready status refreshes in Chinese"), ReadyLabel->GetText().ToString(), FString(TEXT("\u5df2\u51c6\u5907")));
			TestEqual(TEXT("Cancel action refreshes in Chinese"), Title->GetText().ToString(), FString(TEXT("\u53d6\u6d88\u51c6\u5907")));
			ArenaLobbyTests::CapturePreviewIfRendering(LobbyWidget, TEXT("Lobby_GuestReady_zh.png"));
			Localization.DisableGameLocalizationPreview();
			Localization.WaitForAsyncTasks();
		}
		ArenaLobbyTests::CapturePreviewIfRendering(LobbyWidget, TEXT("Lobby_GuestReady_1080p.png"));
		if (LastOrange)
		{
			TestTrue(TEXT("Ready locks the destination but keeps it clickable for help"),
				LastOrange->GetSlotSnapshot().bIsReadyLocked && LastOrange->IsInteractionEnabled());
			TestTrue(TEXT("Ready guest stays in the original row"), GuestRow->GetSlotSnapshot().bIsReady);
		}
		GuestRow->SetAnimationCurrentTime(Sweep, Sweep->GetEndTime() * 0.5f);
		GuestRow->FlushAnimations();
		const float SweepTime = GuestRow->GetAnimationCurrentTime(Sweep);
		LobbyWidget->SetAnimationCurrentTime(Burst, Burst->GetEndTime() * 0.25f);
		LobbyWidget->FlushAnimations();
		const float BurstTime = LobbyWidget->GetAnimationCurrentTime(Burst);
		LobbyWidget->RefreshLobbySnapshot(false);
		TestTrue(TEXT("Polling does not restart confirmation"), BurstTime > 0.0f
			&& FMath::IsNearlyEqual(BurstTime, LobbyWidget->GetAnimationCurrentTime(Burst)));
		TestTrue(TEXT("An unchanged refresh keeps the sweep position"), SweepTime > 0.0f
			&& FMath::IsNearlyEqual(SweepTime, GuestRow->GetAnimationCurrentTime(Sweep)));
		TestTrue(TEXT("Guest cancels with the same button"), ArenaLobbyTests::InvokeCommonButtonClick(StartGameButton));
		LobbyWidget->FlushAnimations();
		TestFalse(TEXT("Cancelling interrupts confirmation"), LobbyWidget->IsAnimationPlaying(Burst));
		TestTrue(TEXT("Cancellation hides the effect immediately"), FMath::IsNearlyZero(BurstImage->GetRenderOpacity()));
		TestTrue(TEXT("Cancellation restores the unready label immediately"), ArenaLobbyTests::ShowsGuestStatus(GuestRow, false));
		TestTrue(TEXT("Cancellation interrupts the sweep in reverse"), GuestRow->IsAnimationPlaying(Sweep)
			&& !GuestRow->IsAnimationPlayingForward(Sweep));
		LobbyWidget->RefreshLobbySnapshot(true);
		LobbyWidget->RefreshLobbySnapshot(false);
		TestTrue(TEXT("Resync and polling keep the same label"), ArenaLobbyTests::ShowsGuestStatus(GuestRow, false));
		TestFalse(TEXT("Resync stops the sweep"), GuestRow->IsAnimationPlaying(Sweep));
		TestEqual(TEXT("Resync clears the material phase"), ArenaLobbyTests::GetCardScalar(GuestRow, TEXT("ReadyPhase")), 0.0f);
		TestFalse(TEXT("Cancellation reaches the server"), LobbyGameState->IsPlayerReady(GuestPS));
		if (LastOrange)
		{
			TestFalse(TEXT("Cancellation releases the destination"), LastOrange->GetSlotSnapshot().bIsReadyLocked);
			TestTrue(TEXT("The guest can now move across teams"), ArenaLobbyTests::InvokeCommonButtonClick(LastOrange));
			TestTrue(TEXT("The destination shows the unready label"), LastOrange->GetSlotSnapshot().bIsLocalPlayer
				&& !LastOrange->GetSlotSnapshot().bIsReady && ArenaLobbyTests::ShowsGuestStatus(LastOrange, false));
			TestFalse(TEXT("Changing seats does not start a readiness sweep"), LastOrange->IsAnimationPlaying(Sweep));
			UWidget* OldBadge = GuestRow->GetWidgetFromName(TEXT("ReadyBadge"));
			TestTrue(TEXT("Vacating the previous seat hides its label"), OldBadge && !OldBadge->IsVisible());
			TestTrue(TEXT("Move back to the original seat"), ArenaLobbyTests::InvokeCommonButtonClick(GuestRow));
		}
		TestTrue(TEXT("Cancelling clears the status without showing a slot count"), LobbyWidget->GetLobbySnapshot().StatusText.IsEmpty());
		if (Title)
		{
			TestEqual(TEXT("Cancellation restores Ready"), Title->GetText().ToString(),
				NSLOCTEXT("ArenaLobbyWidget", "ReadyLabel", "READY").ToString());
		}
		TestTrue(TEXT("Immediately confirming again starts a new effect"),
			ArenaLobbyTests::InvokeCommonButtonClick(StartGameButton) && LobbyWidget->IsAnimationPlaying(Burst));
		LobbyWidget->DeactivateWidget();
		TestFalse(TEXT("Leaving interrupts the effect"), LobbyWidget->IsAnimationPlaying(Burst));
		LobbyWidget->ActivateWidget();
		TestTrue(TEXT("Reopening while ready keeps the label without replaying confirmation"),
			LobbyWidget->GetLobbySnapshot().bLocalPlayerReady && !LobbyWidget->IsAnimationPlaying(Burst));
		TestTrue(TEXT("The guest can still cancel after reopening"), ArenaLobbyTests::InvokeCommonButtonClick(StartGameButton));
	}

	// Switch back to Host.
	GuestPS->SetOwner(nullptr);
	Context.PlayerController->PlayerState = HostPS;
	for (AArenaPlayerState* Guest : { AllyPS, LongHighPingPS, GuestPS })
	{
		TestTrue(TEXT("Guest can ready up"), LobbyGameMode->TrySetLobbyReady(Guest, true));
	}
	LobbyWidget->RefreshLobbySnapshot(false);
	TestFalse(TEXT("All ready never sets a personal host flag"), LobbyWidget->GetLobbySnapshot().bLocalPlayerReady);
	TestTrue(TEXT("The host can start without filling all seats"), LobbyWidget->GetLobbySnapshot().bCanUseLobbyAction);
	TestTrue(TEXT("All ready enables Start and restores navigation"),
		StartGameButton && StartGameButton->IsInteractionEnabled() && StartGameButton->GetIsFocusable());
	LobbyWidget->RefreshLobbySnapshot(true);
	TestTrue(TEXT("A ready guest is highlighted on initial sync without a sweep"),
		ArenaLobbyTests::ShowsGuestStatus(Team2Slot0, true) && !ArenaLobbyTests::IsPlayingSeatAnimation(Team2Slot0, TEXT("ReadySweep")));
	TestEqual(TEXT("All ready does not highlight the host"), ArenaLobbyTests::GetCardScalar(FirstOrange, TEXT("Confirmed")), 0.0f);
	ArenaLobbyTests::CapturePreviewIfRendering(LobbyWidget, TEXT("Lobby_HostReady_1080p.png"));

	// 5. Verify clicking real W_BoundActionButton opens Controls overlay, swaps Leave->Back, and uses shared W_ArenaButtonTab tabs.
	if (BoundControlsBtn)
	{
		TestTrue(TEXT("Controls action accepts a click"), ArenaLobbyTests::InvokeCommonButtonClick(BoundControlsBtn));
		ArenaLobbyTests::FlushActionBarTick();
	}
	TestTrue(TEXT("Clicking W_BottomActionBar LobbyControls opens Controls overlay"), LobbyWidget->IsControlsOverlayOpen());
	TestFalse(TEXT("Controls blocks open seats"), ArenaLobbyTests::InvokeCommonButtonClick(LastOrange));
	LobbyWidget->RequestStartGame();
	TestFalse(TEXT("The hidden start action cannot run behind Controls"), LobbyGameMode->IsStartGameRequested());
	if (ControlsOverlay)
	{
		TestEqual(TEXT("ControlsOverlay visible when open"), ControlsOverlay->GetVisibility(), ESlateVisibility::Visible);
	}
	if (ControlsBackButton)
	{
		TestEqual(TEXT("Controls overlay focuses ControlsBackButton"), LobbyWidget->GetDesiredFocusTarget(), Cast<UWidget>(ControlsBackButton));
	}

	// Verify Leave action swapped to non-destructive LobbyCloseControls while Controls overlay is open.
	TestNull(TEXT("LobbyLeave hidden while Controls overlay is open"), ArenaLobbyTests::FindBoundActionButton(ActionBar, FName(TEXT("LobbyLeave"))));
	UArenaBoundActionButton* BoundCloseBtn = ArenaLobbyTests::FindBoundActionButton(ActionBar, FName(TEXT("LobbyCloseControls")));
	TestNotNull(TEXT("LobbyCloseControls shown while Controls overlay is open"), BoundCloseBtn);
	if (BoundCloseBtn)
	{
		TestFalse(TEXT("LobbyCloseControls is non-destructive"), BoundCloseBtn->GetIsDestructive());
	}

	// Verify shared W_HorizontalTabList & W_ArenaButtonTab instances + KBM/Gamepad switching.
	if (ControlsTabList)
	{
		TestEqual(TEXT("ControlsTabList registers 2 tabs"), ControlsTabList->GetTabCount(), 2);
		UCommonButtonBase* KbmTabBtn = ControlsTabList->GetTabButtonBaseByID(FName(TEXT("KeyboardMouse")));
		UCommonButtonBase* PadTabBtn = ControlsTabList->GetTabButtonBaseByID(FName(TEXT("Gamepad")));
		TestTrue(TEXT("KeyboardMouse tab uses UArenaTabButtonBase (W_ArenaButtonTab)"), KbmTabBtn && KbmTabBtn->IsA<UArenaTabButtonBase>());
		TestTrue(TEXT("Gamepad tab uses UArenaTabButtonBase (W_ArenaButtonTab)"), PadTabBtn && PadTabBtn->IsA<UArenaTabButtonBase>());

		ArenaLobbyTests::CapturePreviewIfRendering(LobbyWidget, TEXT("Lobby_Controls_KBM_1080p.png"), FVector2D(1920.0f, 1080.0f));

		UCommonInputSubsystem* InputSubsystem = UCommonInputSubsystem::Get(Context.LocalPlayer);
		if (TestNotNull(TEXT("Local player has a CommonInput subsystem"), InputSubsystem))
		{
			InputSubsystem->SetCurrentInputType(ECommonInputType::Gamepad);
			ArenaLobbyTests::FlushActionBarTick();
			// Check the actual platform fallback, without overriding the device name in the test.
			const UCommonInputPlatformSettings* InputSettings = UCommonInputPlatformSettings::Get();
			const FName PadName = InputSubsystem->GetCurrentGamepadName();
			FSlateBrush ControlsBrush;
			FSlateBrush BackBrush;
			TestTrue(TEXT("Default controller has an icon for Controls"), InputSettings
				&& InputSettings->TryGetInputBrush(ControlsBrush, EKeys::Gamepad_FaceButton_Top, ECommonInputType::Gamepad, PadName)
				&& ControlsBrush.GetResourceObject());
			TestTrue(TEXT("Default controller has an icon for Back and Leave"), InputSettings
				&& InputSettings->TryGetInputBrush(BackBrush, EKeys::Gamepad_FaceButton_Right, ECommonInputType::Gamepad, PadName)
				&& BackBrush.GetResourceObject());
			TestTrue(TEXT("Switching to Gamepad input syncs Controls overlay to Gamepad tab"), LobbyWidget->GetLobbySnapshot().bControlsShowGamepad);
			TestEqual(TEXT("ControlsTabList active tab synced to Gamepad"), ControlsTabList->GetSelectedTabId(), FName(TEXT("Gamepad")));
			ArenaLobbyTests::CapturePreviewIfRendering(LobbyWidget, TEXT("Lobby_Controls_Gamepad_1080p.png"), FVector2D(1920.0f, 1080.0f));

			InputSubsystem->SetCurrentInputType(ECommonInputType::MouseAndKeyboard);
			ArenaLobbyTests::FlushActionBarTick();
			TestFalse(TEXT("Switching back to MouseAndKeyboard syncs Controls tab back"), LobbyWidget->GetLobbySnapshot().bControlsShowGamepad);
			TestEqual(TEXT("ControlsTabList active tab synced back to KeyboardMouse"), ControlsTabList->GetSelectedTabId(), FName(TEXT("KeyboardMouse")));
		}
	}

	// Click real W_BottomActionBar CloseControls button to close overlay and restore LeaveLobby + focus.
	if (BoundCloseBtn)
	{
		TestTrue(TEXT("Close action accepts a click"), ArenaLobbyTests::InvokeCommonButtonClick(BoundCloseBtn));
		ArenaLobbyTests::FlushActionBarTick();
	}
	TestFalse(TEXT("Clicking LobbyCloseControls closes Controls overlay"), LobbyWidget->IsControlsOverlayOpen());
	TestNotNull(TEXT("LobbyLeave restored in W_BottomActionBar after closing Controls"),
		ArenaLobbyTests::FindBoundActionButton(ActionBar, FName(TEXT("LobbyLeave"))));
	if (StartGameButton)
	{
		TestEqual(TEXT("Closing Controls restores Host focus to StartGameButton"), LobbyWidget->GetDesiredFocusTarget(), Cast<UWidget>(StartGameButton));
	}

	// 6. Verify neutral unassigned fallback (never fabricate/guess teams) & dynamic leave.
	AArenaPlayerState* UnassignedPS = ArenaLobbyTests::SpawnLobbyPlayer(Context.World, LobbyGameState, TEXT("PendingPilot"), INDEX_NONE, 10, 5);
	if (TestNotNull(TEXT("Unassigned player spawned"), UnassignedPS))
	{
		const FArenaLobbySnapshot& UnassignedSnap = LobbyWidget->GetLobbySnapshot();
		TestEqual(TEXT("Unassigned player stays out of Team 1"), UnassignedSnap.Team1Count, 2);
		TestEqual(TEXT("Unassigned player stays out of Team 2"), UnassignedSnap.Team2Count, 2);
		TestEqual(TEXT("UnassignedCount is 1"), UnassignedSnap.UnassignedCount, 1);
		CheckMatchup(2, 2);
		TestFalse(TEXT("UnassignedStatusText is populated"), UnassignedSnap.UnassignedStatusText.IsEmpty());
		ArenaLobbyTests::CapturePreviewIfRendering(LobbyWidget, TEXT("Lobby_Unassigned_1080p.png"), FVector2D(1920.0f, 1080.0f));
		LobbyGameState->RemovePlayerState(UnassignedPS);
	}

	LobbyGameState->RemovePlayerState(GuestPS);
	TestNull(TEXT("Removing a player frees their row"), LobbyGameState->GetSlotOccupant(2, 1));
	TestEqual(TEXT("Dynamic leave reduces Team2Count to 1"), LobbyWidget->GetLobbySnapshot().Team2Count, 1);
	CheckMatchup(2, 1);
	UArenaLobbySlotWidget* MiddleCyan = Cast<UArenaLobbySlotWidget>(LobbyWidget->GetWidgetFromName(TEXT("Team2Slot1")));
	if (TestNotNull(TEXT("Second cyan row exists"), MiddleCyan))
	{
		TestTrue(TEXT("Departure releases the hit target immediately"), MiddleCyan->IsInteractionEnabled());
		TestEqual(TEXT("A vacated row loses its ready frame"), ArenaLobbyTests::GetCardScalar(MiddleCyan, TEXT("Confirmed")), 0.0f);
		TestTrue(TEXT("Guest departure animates"), ArenaLobbyTests::IsPlayingSeatAnimation(MiddleCyan, TEXT("LeaveCyan")));
		AArenaPlayerState* NewGuest = ArenaLobbyTests::SpawnLobbyPlayer(Context.World, LobbyGameState, TEXT("Nova"), 2, 9, 6);
		if (TestNotNull(TEXT("New guest reuses departing seat"), NewGuest))
		{
			TestTrue(TEXT("The new guest starts with the unready label"),
				!MiddleCyan->GetSlotSnapshot().bIsReady && ArenaLobbyTests::ShowsGuestStatus(MiddleCyan, false));
			TestTrue(TEXT("New arrival supersedes the exit"), ArenaLobbyTests::IsPlayingSeatAnimation(MiddleCyan, TEXT("JoinCyan")));
			TestFalse(TEXT("Departure was interrupted"), ArenaLobbyTests::IsPlayingSeatAnimation(MiddleCyan, TEXT("LeaveCyan")));
			TestEqual(TEXT("The new identity takes effect immediately"), MiddleCyan->GetSlotSnapshot().PlayerName.ToString(), FString(TEXT("Nova")));
			LobbyGameState->RemovePlayerState(NewGuest);
		}
	}

	// 7. Verify Host StartGame refused-travel rollback (never stuck Busy) and accepted start + re-entrancy guard.
	Context.World->NextURL = TEXT("/Game/Maps/BusyPlaceholder");
	LobbyWidget->RequestStartGame();
	TestFalse(TEXT("Pending NextURL refusal does not leave bIsStartingMatch stuck true"), LobbyWidget->GetLobbySnapshot().bIsStartingMatch);
	if (StartGameButton)
	{
		TestFalse(TEXT("Pending NextURL refusal does not leave StartGameButton stuck Busy"), StartGameButton->GetIsBusy());
	}
	Context.World->NextURL.Empty();

	int32 TravelCallCount = 0;
	FString CapturedTravelURL;
	LobbyGameMode->StartGameTravelOverrideForTesting = [&TravelCallCount, &CapturedTravelURL](UWorld*, const FString& TargetURL)
	{
		++TravelCallCount;
		CapturedTravelURL = TargetURL;
		return false;
	};
	LobbyWidget->RequestStartGame();
	TestEqual(TEXT("Starting a countdown does not travel immediately"), TravelCallCount, 0);
	TestTrue(TEXT("The widget shows the countdown"), LobbyWidget->GetLobbySnapshot().bIsCountingDown);
	TestFalse(TEXT("Seat selection locks during the countdown"), ArenaLobbyTests::InvokeCommonButtonClick(LastCyan));
	TestFalse(TEXT("A second start click is blocked"), ArenaLobbyTests::InvokeCommonButtonClick(StartGameButton));
	UWidget* CountRow = LobbyWidget->GetWidgetFromName(TEXT("CenterCountRow"));
	UWidget* VersusRow = LobbyWidget->GetWidgetFromName(TEXT("VsRow"));
	UTextBlock* Countdown = Cast<UTextBlock>(LobbyWidget->GetWidgetFromName(TEXT("CountdownText")));
	if (TestNotNull(TEXT("Countdown replaces the central matchup"), Countdown)
		&& TestNotNull(TEXT("The matchup has a separate VS row"), VersusRow) && CountRow && Caption)
	{
		TestTrue(TEXT("Only the countdown is visible"),
			Countdown->IsVisible() && !CountRow->IsVisible() && !VersusRow->IsVisible() && !Caption->IsVisible());
		TestEqual(TEXT("Countdown starts at ten"), Countdown->GetText().ToString(), FText::AsNumber(10).ToString());
	}
	ArenaLobbyTests::CapturePreviewIfRendering(LobbyWidget, TEXT("Lobby_Countdown_1080p.png"));
	LobbyGameMode->FinishCountdownForTesting();
	if (Countdown && CountRow && VersusRow && Caption)
	{
		TestTrue(TEXT("Matchup is restored after a failed start"),
			!Countdown->IsVisible() && CountRow->IsVisible() && VersusRow->IsVisible() && Caption->IsVisible());
	}
	TestEqual(TEXT("ServerTravel refusal hook invoked once"), TravelCallCount, 1);
	TestFalse(TEXT("Refused ServerTravel rolls back IsStartGameRequested"), LobbyGameMode->IsStartGameRequested());
	TestFalse(TEXT("Refused travel clears the host handoff"), HostPS->IsPendingLobbyTeamPreservation());
	TestFalse(TEXT("Refused travel clears the guest handoff"), LongHighPingPS->IsPendingLobbyTeamPreservation());
	TestFalse(TEXT("Refused ServerTravel does not leave bIsStartingMatch stuck true"), LobbyWidget->GetLobbySnapshot().bIsStartingMatch);
	if (StartGameButton)
	{
		TestFalse(TEXT("Refused ServerTravel does not leave StartGameButton stuck Busy"), StartGameButton->GetIsBusy());
	}

	LobbyGameMode->StartGameTravelOverrideForTesting = [&TravelCallCount, &CapturedTravelURL](UWorld*, const FString& TargetURL)
	{
		++TravelCallCount;
		CapturedTravelURL = TargetURL;
		return true;
	};
	TestTrue(TEXT("Host clicks the actual StartGameButton"), ArenaLobbyTests::InvokeCommonButtonClick(StartGameButton));
	TestTrue(TEXT("New countdown is active"), LobbyGameState->IsCountingDown());
	LobbyGameMode->FinishCountdownForTesting();
	TestEqual(TEXT("Accepted Host RequestStartGame invokes travel once"), TravelCallCount, 2);
	TestEqual(TEXT("Match travel URL targets PVP_Resize_and_Design?listen"), CapturedTravelURL, FString(TEXT("/Game/Maps/PVP_Resize_and_Design?listen")));
	TestTrue(TEXT("Host RequestStartGame marks AArenaLobbyGameMode started"), LobbyGameMode->IsStartGameRequested());
	TestTrue(TEXT("A seat cannot change during travel"),
		LobbyGameMode->TryMoveToLobbySlot(HostPS, 2, 2) == EArenaLobbySeatResult::Rejected);
	TestFalse(TEXT("Open rows lock after start"), ArenaLobbyTests::InvokeCommonButtonClick(LastCyan));
	TestTrue(TEXT("Accepted travel preserves both lobby teams"),
		HostPS->IsPendingLobbyTeamPreservation() && LongHighPingPS->IsPendingLobbyTeamPreservation());
	TestTrue(TEXT("Host RequestStartGame marks bIsStartingMatch true"), LobbyWidget->GetLobbySnapshot().bIsStartingMatch);
	if (StartGameButton)
	{
		TestTrue(TEXT("Host RequestStartGame sets StartGameButton Busy"), StartGameButton->GetIsBusy());
		TestFalse(TEXT("Starting action is locked during countdown"),
			StartGameButton->IsInteractionEnabled() || StartGameButton->GetIsFocusable());
	}
	// Second call is blocked by re-entrancy guard without invoking travel again.
	TestFalse(TEXT("Second TryStartGame call rejected by re-entrancy guard"), LobbyGameMode->TryStartGame(Context.PlayerController));
	TestEqual(TEXT("Re-entrant call did not invoke travel a third time"), TravelCallCount, 2);
	LobbyGameMode->StartGameTravelOverrideForTesting = nullptr;

	// 8. Verify deactivation unbinds listeners cleanly and reactivation re-syncs without stale state.
	LobbyWidget->DeactivateWidget();
	LobbyGameState->RemovePlayerState(AllyPS);
	TestEqual(TEXT("Deactivated widget ignores stale updates"), LobbyWidget->GetLobbySnapshot().Team1Count, 2);

	LobbyWidget->ActivateWidget();
	TestEqual(TEXT("Reactivated widget re-syncs live roster"), LobbyWidget->GetLobbySnapshot().Team1Count, 1);

	LobbyWidget->DeactivateWidget();
	LobbyWidget->RemoveFromParent();
	return true;
}

namespace ArenaLobbyTests
{
	static UWorld* FindActivePieWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			if (Context.WorldType == EWorldType::PIE && Context.World())
			{
				return Context.World();
			}
		}
		return nullptr;
	}

	class FArenaLobbyEndToEndFlowCommand : public IAutomationLatentCommand
	{
	public:
		explicit FArenaLobbyEndToEndFlowCommand(FAutomationTestBase* InTest)
			: Test(InTest)
			, DeadlineSeconds(FPlatformTime::Seconds() + 30.0)
		{
		}

		virtual bool Update() override
		{
			if (FPlatformTime::Seconds() > DeadlineSeconds)
			{
				Test->AddError(FString::Printf(TEXT("Lobby E2E PIE test timed out at stage %d"), static_cast<int32>(Stage)));
				return true;
			}

			UWorld* PieWorld = FindActivePieWorld();
			if (!PieWorld)
			{
				return false;
			}

			const FGameplayTag MenuLayerTag = FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Menu"));
			const FGameplayTag ModalLayerTag = FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Modal"));

			if (Stage == EStage::VerifyReturnedToFrontEnd)
			{
				const FString MapName = PieWorld->GetOutermost()->GetName();
				if (MapName.Contains(TEXT("GameStartupMap")))
				{
					Test->AddInfo(FString::Printf(TEXT("Confirmed Leave Lobby returned to %s"), *MapName));
					return true;
				}
				return false;
			}

			APlayerController* PC = PieWorld->GetFirstPlayerController();
			if (!PC || !PC->GetLocalPlayer())
			{
				return false;
			}

			UPrimaryGameLayout* RootLayout = UPrimaryGameLayout::GetPrimaryGameLayout(PC);
			if (!RootLayout)
			{
				return false;
			}

			UCommonActivatableWidgetContainerBase* MenuLayer = RootLayout->GetLayerWidget(MenuLayerTag);
			UCommonActivatableWidgetContainerBase* ModalLayer = RootLayout->GetLayerWidget(ModalLayerTag);
			UArenaLobbyWidget* LobbyWidget = MenuLayer ? Cast<UArenaLobbyWidget>(MenuLayer->GetActiveWidget()) : nullptr;

			switch (Stage)
			{
			case EStage::WaitForLobbyReady:
			{
				if (!LobbyWidget || !LobbyWidget->IsActivated())
				{
					return false;
				}

				UCommonBoundActionBar* ActionBar = LobbyWidget->ResolveCommonBoundActionBar();
				UArenaBoundActionButton* ControlsBtn = FindBoundActionButton(ActionBar, FName(TEXT("LobbyControls")));
				UArenaBoundActionButton* LeaveBtn = FindBoundActionButton(ActionBar, FName(TEXT("LobbyLeave")));
				if (!ActionBar || !ControlsBtn || !LeaveBtn)
				{
					return false;
				}

				AArenaLobbyGameMode* LobbyGM = PieWorld->GetAuthGameMode<AArenaLobbyGameMode>();
				AArenaLobbyGameState* LobbyGS = PieWorld->GetGameState<AArenaLobbyGameState>();
				Test->TestNotNull(TEXT("PIE Lobby uses AArenaLobbyGameMode"), LobbyGM);
				Test->TestNotNull(TEXT("PIE Lobby uses AArenaLobbyGameState"), LobbyGS);
				Test->TestTrue(TEXT("PIE Host is authoritative host"), LobbyWidget->GetLobbySnapshot().bLocalPlayerIsHost);
				Test->TestEqual(TEXT("PIE Host is assigned Team 1"), LobbyWidget->GetLobbySnapshot().Team1Count, 1);
				Test->TestFalse(TEXT("PIE LobbyControls button is non-destructive"), ControlsBtn->GetIsDestructive());
				Test->TestTrue(TEXT("PIE LobbyControls button accepts focus"), ControlsBtn->GetIsFocusable());
				Test->TestTrue(TEXT("PIE LobbyLeave button is destructive"), LeaveBtn->GetIsDestructive());

				// Trigger real Controls action button.
				Test->TestTrue(TEXT("Clicked production LobbyControls W_BoundActionButton"), InvokeCommonButtonClick(ControlsBtn));
				Stage = EStage::VerifyControlsAndClose;
				return false;
			}
			case EStage::VerifyControlsAndClose:
			{
				if (!LobbyWidget || !LobbyWidget->IsControlsOverlayOpen())
				{
					return false;
				}

				UCommonBoundActionBar* ActionBar = LobbyWidget->ResolveCommonBoundActionBar();
				UArenaBoundActionButton* CloseControlsBtn = FindBoundActionButton(ActionBar, FName(TEXT("LobbyCloseControls")));
				if (!CloseControlsBtn)
				{
					return false;
				}

				Test->TestNull(TEXT("PIE LobbyLeave hidden while Controls overlay is open"), FindBoundActionButton(ActionBar, FName(TEXT("LobbyLeave"))));
				Test->TestFalse(TEXT("PIE LobbyCloseControls is non-destructive"), CloseControlsBtn->GetIsDestructive());

				UArenaTabListWidgetBase* TabList = Cast<UArenaTabListWidgetBase>(LobbyWidget->GetWidgetFromName(TEXT("ControlsTabList")));
				if (Test->TestNotNull(TEXT("PIE ControlsTabList present"), TabList))
				{
					Test->TestEqual(TEXT("PIE ControlsTabList has 2 tabs"), TabList->GetTabCount(), 2);
					Test->TestTrue(TEXT("PIE Select Gamepad tab via shared TabList"), TabList->SelectTabByID(FName(TEXT("Gamepad"))));
					Test->TestTrue(TEXT("PIE Controls switched to Gamepad"), LobbyWidget->GetLobbySnapshot().bControlsShowGamepad);
					Test->TestTrue(TEXT("PIE Select KeyboardMouse tab via shared TabList"), TabList->SelectTabByID(FName(TEXT("KeyboardMouse"))));
					Test->TestFalse(TEXT("PIE Controls switched back to KBM"), LobbyWidget->GetLobbySnapshot().bControlsShowGamepad);
				}

				Test->TestTrue(TEXT("Clicked production LobbyCloseControls W_BoundActionButton"), InvokeCommonButtonClick(CloseControlsBtn));
				Stage = EStage::TriggerLeaveForCancel;
				return false;
			}
			case EStage::TriggerLeaveForCancel:
			{
				if (!LobbyWidget || LobbyWidget->IsControlsOverlayOpen())
				{
					return false;
				}

				UCommonBoundActionBar* ActionBar = LobbyWidget->ResolveCommonBoundActionBar();
				UArenaBoundActionButton* LeaveBtn = FindBoundActionButton(ActionBar, FName(TEXT("LobbyLeave")));
				if (!LeaveBtn)
				{
					return false;
				}

				Test->TestTrue(TEXT("Clicked production LobbyLeave W_BoundActionButton (Cancel test)"), InvokeCommonButtonClick(LeaveBtn));
				Stage = EStage::WaitModalAndClickCancel;
				return false;
			}
			case EStage::WaitModalAndClickCancel:
			{
				UArenaConfirmationScreen* Dialog = ModalLayer ? Cast<UArenaConfirmationScreen>(ModalLayer->GetActiveWidget()) : nullptr;
				if (!Dialog || !Dialog->IsActivated())
				{
					return false;
				}

				UDynamicEntryBox* Buttons = Cast<UDynamicEntryBox>(Dialog->GetWidgetFromName(TEXT("EntryBox_Buttons")));
				if (!Test->TestNotNull(TEXT("PIE Leave dialog has EntryBox_Buttons"), Buttons)
					|| !Test->TestEqual(TEXT("PIE Leave dialog has YES and NO buttons"), Buttons->GetAllEntries().Num(), 2))
				{
					return true;
				}

				UUserWidget* DeclineButton = Buttons->GetAllEntries()[1];
				Test->TestEqual(TEXT("PIE Leave confirmation default safe focus lands on NO"),
					Dialog->GetDesiredFocusTarget(), Cast<UWidget>(DeclineButton));
				Test->TestTrue(TEXT("Clicked production NO button on W_ConfirmationDefault"), InvokeCommonButtonClick(DeclineButton));
				Stage = EStage::VerifyCancelAndTriggerConfirm;
				return false;
			}
			case EStage::VerifyCancelAndTriggerConfirm:
			{
				if (ModalLayer && ModalLayer->GetActiveWidget() != nullptr)
				{
					return false;
				}

				const FString MapName = PieWorld->GetOutermost()->GetName();
				Test->TestTrue(TEXT("Cancelling leave keeps player in /Game/Maps/Lobby"), MapName.Contains(TEXT("Lobby")));
				Test->TestTrue(TEXT("Lobby widget remains active after cancelling leave"), LobbyWidget && LobbyWidget->IsActivated());
				if (LobbyWidget)
				{
					UWidget* Controls = FindBoundActionButton(LobbyWidget->ResolveCommonBoundActionBar(), TEXT("LobbyControls"));
					Test->TestEqual(TEXT("Cancelling leave while alone returns focus to Controls"),
						LobbyWidget->GetDesiredFocusTarget(), Controls);
				}

				UCommonBoundActionBar* ActionBar = LobbyWidget ? LobbyWidget->ResolveCommonBoundActionBar() : nullptr;
				UArenaBoundActionButton* LeaveBtn = FindBoundActionButton(ActionBar, FName(TEXT("LobbyLeave")));
				if (!LeaveBtn)
				{
					return false;
				}

				Test->TestTrue(TEXT("Clicked production LobbyLeave W_BoundActionButton (Confirm test)"), InvokeCommonButtonClick(LeaveBtn));
				Stage = EStage::WaitModalAndClickConfirm;
				return false;
			}
			case EStage::WaitModalAndClickConfirm:
			{
				UArenaConfirmationScreen* Dialog = ModalLayer ? Cast<UArenaConfirmationScreen>(ModalLayer->GetActiveWidget()) : nullptr;
				if (!Dialog || !Dialog->IsActivated())
				{
					return false;
				}

				UDynamicEntryBox* Buttons = Cast<UDynamicEntryBox>(Dialog->GetWidgetFromName(TEXT("EntryBox_Buttons")));
				if (!Test->TestNotNull(TEXT("PIE Confirm Leave dialog has EntryBox_Buttons"), Buttons)
					|| !Test->TestEqual(TEXT("PIE Confirm Leave dialog has YES and NO buttons"), Buttons->GetAllEntries().Num(), 2))
				{
					return true;
				}

				UUserWidget* ConfirmButton = Buttons->GetAllEntries()[0];
				Test->TestTrue(TEXT("Clicked production YES button on W_ConfirmationDefault"), InvokeCommonButtonClick(ConfirmButton));
				Stage = EStage::VerifyReturnedToFrontEnd;
				return false;
			}
			case EStage::VerifyReturnedToFrontEnd:
			default:
				return false;
			}
		}

	private:
		enum class EStage : uint8
		{
			WaitForLobbyReady,
			VerifyControlsAndClose,
			TriggerLeaveForCancel,
			WaitModalAndClickCancel,
			VerifyCancelAndTriggerConfirm,
			WaitModalAndClickConfirm,
			VerifyReturnedToFrontEnd
		};

		FAutomationTestBase* Test = nullptr;
		EStage Stage = EStage::WaitForLobbyReady;
		double DeadlineSeconds = 0.0;
	};
}

static bool StartSoloLobbyPIE(FAutomationTestBase& Test, const TCHAR* MapName = TEXT("/Game/Maps/Lobby"))
{
	if (!GEditor || GEditor->PlayWorld)
	{
		Test.AddError(TEXT("Run in an isolated editor without active PIE."));
		return false;
	}

	FAutomationEditorCommonUtils::LoadMap(MapName);
	const UWorld* EditorWorld = GEditor->GetEditorWorldContext().World();
	if (!EditorWorld || EditorWorld->GetOutermost()->GetName() != MapName)
	{
		Test.AddError(FString::Printf(TEXT("Failed to load %s for lobby PIE verification."), MapName));
		return false;
	}

	ULevelEditorPlaySettings* PlaySettings = NewObject<ULevelEditorPlaySettings>();
	PlaySettings->SetPlayNetMode(PIE_Standalone);
	PlaySettings->SetPlayNumberOfClients(1);
	PlaySettings->SetRunUnderOneProcess(true);
	PlaySettings->SetClientWindowSize(FIntPoint(1280, 720));

	FRequestPlaySessionParams Params;
	Params.EditorPlaySettings = PlaySettings;
	Params.bAllowOnlineSubsystem = false;

	GEditor->RequestPlaySession(Params);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyEndToEndControlsAndLeaveFlowTest, "Arena.UI.Lobby.EndToEndControlsAndLeaveFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbyEndToEndControlsAndLeaveFlowTest::RunTest(const FString& Parameters)
{
	if (!StartSoloLobbyPIE(*this))
	{
		return false;
	}
	ADD_LATENT_AUTOMATION_COMMAND(ArenaLobbyTests::FArenaLobbyEndToEndFlowCommand(this));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

static bool TravelToHostedLobby(APlayerController* PC)
{
	// Use Host Game's travel URL without advertising a session or signing in.
	UClass* MenuClass = LoadClass<UArenaMainMenuWidget>(nullptr, TEXT("/Game/UI/Menu/W_MainMenu.W_MainMenu_C"));
	UArenaMainMenuWidget* Menu = MenuClass ? CreateWidget<UArenaMainMenuWidget>(PC, MenuClass) : nullptr;
	UCommonSession_HostSessionRequest* Request = Menu ? Menu->CreateHostSessionRequest() : nullptr;
	return PC->GetWorld()->GetNetMode() == NM_Standalone && Request && PC->GetWorld()->ServerTravel(Request->ConstructTravelURL());
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyStartSoloTest, "Arena.UI.Lobby.StartSolo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbyStartSoloTest::RunTest(const FString& Parameters)
{
	if (!StartSoloLobbyPIE(*this, TEXT("/Game/Maps/GameStartupMap")))
	{
		return false;
	}

	enum class EStage : uint8 { Host, Lobby, Match };
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
		[this, Stage = EStage::Host, Deadline = FPlatformTime::Seconds() + 120.0]() mutable
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				AddError(FString::Printf(TEXT("Solo start timed out at stage %d"), static_cast<int32>(Stage)));
				return true;
			}
			UWorld* World = ArenaLobbyTests::FindActivePieWorld();
			APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
			if (!PC || !World->HasBegunPlay())
			{
				return false;
			}
			if (Stage == EStage::Host)
			{
				Stage = EStage::Lobby;
				return !TestTrue(TEXT("Host Game travels to the lobby"), TravelToHostedLobby(PC));
			}
			if (Stage == EStage::Lobby)
			{
				const AArenaLobbyGameState* Lobby = World->GetGameState<AArenaLobbyGameState>();
				if (!Lobby || !Lobby->HasLobbySlot(PC->PlayerState))
				{
					return false;
				}
				TestTrue(TEXT("Host is alone in the listen lobby"), World->GetNetMode() == NM_ListenServer
					&& Lobby->GetHostPlayerState() == PC->PlayerState && Lobby->GetOccupiedSeatCount() == 1);
				PC->ConsoleCommand(TEXT("Arena.UI.Lobby.StartSolo"));
				Stage = EStage::Match;
				return !TestTrue(TEXT("Console command starts the countdown"), Lobby->IsCountingDown());
			}
			const UArenaGamePhaseSubsystem* Phases = World->GetSubsystem<UArenaGamePhaseSubsystem>();
			if (!World->GetMapName().EndsWith(TEXT("PVP_Resize_and_Design")) || !Phases
				|| !Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing"))) || !Cast<AArenaCharacter>(PC->GetPawn()))
			{
				return false;
			}
			TestTrue(TEXT("The host reaches gameplay without a synthetic guest"),
				World->GetGameState()->PlayerArray.Num() == 1 && PC->IsLocalController() && PC->HasAuthority());
			return true;
		}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

static bool RunSoloGuestTest(FAutomationTestBase& Test, bool bHostFromMenu)
{
	if (!StartSoloLobbyPIE(Test, bHostFromMenu ? TEXT("/Game/Maps/GameStartupMap") : TEXT("/Game/Maps/Lobby")))
	{
		return false;
	}

	enum class EStep : uint8 { Ready, TryMove, Notice, WaitForDismissal, Cancel, Move };
	auto CheckGuest = [&Test, bHostFromMenu, bTravelRequested = false, Step = EStep::Ready,
		Deadline = FPlatformTime::Seconds() + 45.0]() mutable
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			Test.AddError(TEXT("Timed out waiting for the solo lobby or its seat lock notice."));
			return true;
		}
		UWorld* World = ArenaLobbyTests::FindActivePieWorld();
		APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (bHostFromMenu && !bTravelRequested)
		{
			if (!PC || !World->HasBegunPlay())
			{
				return false;
			}

			if (!Test.TestTrue(TEXT("Standalone PIE can travel using the menu host request"), TravelToHostedLobby(PC)))
			{
				return true;
			}
			bTravelRequested = true;
			return false;
		}

		UPrimaryGameLayout* Root = PC && PC->GetLocalPlayer() ? UPrimaryGameLayout::GetPrimaryGameLayout(PC) : nullptr;
		UCommonActivatableWidgetContainerBase* Layer = Root
			? Root->GetLayerWidget(FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Menu"))) : nullptr;
		UArenaLobbyWidget* View = Layer ? Cast<UArenaLobbyWidget>(Layer->GetActiveWidget()) : nullptr;
		if (!View || !View->IsActivated())
		{
			return false;
		}

		AArenaLobbyGameState* Lobby = World->GetGameState<AArenaLobbyGameState>();
		AArenaLobbyGameMode* Mode = World->GetAuthGameMode<AArenaLobbyGameMode>();
		APlayerState* Local = PC->PlayerState;
		UArenaMenuNavButton* Action = Cast<UArenaMenuNavButton>(View->GetWidgetFromName(TEXT("StartGameButton")));
		UArenaLobbySlotWidget* Row = Cast<UArenaLobbySlotWidget>(View->GetWidgetFromName(TEXT("Team1Slot0")));
		if (!Test.TestTrue(TEXT("Solo lobby has its local player and controls"), Lobby && Mode && Local && Action && Row))
		{
			return true;
		}

		const FArenaLobbySnapshot& Snapshot = View->GetLobbySnapshot();
		const TCHAR* Command = TEXT("Arena.UI.Lobby.Guest");
		auto CheckClick = [&Test, Action, Row, World](bool bReady)
		{
			UWidgetAnimation* Click = ArenaLobbyTests::FindAnimation(Action, TEXT("ActionStateChanged"));
			Test.TestTrue(TEXT("Local click animates the action button"), Click && Action->IsAnimationPlaying(Click));
			UWidgetAnimation* Sweep = ArenaLobbyTests::FindAnimation(Row, TEXT("ReadySweep"));
			Test.TestTrue(TEXT("Only confirmed changes sweep in the corresponding direction"),
				Sweep && Row->IsAnimationPlaying(Sweep) && Row->IsAnimationPlayingForward(Sweep) == bReady);
			Test.TestTrue(TEXT("The label follows the confirmed state immediately"), ArenaLobbyTests::ShowsGuestStatus(Row, bReady));
			if (FApp::CanEverRenderAudio())
			{
				Test.TestEqual(bReady ? TEXT("One ready sound") : TEXT("One cancel sound"),
					ArenaLobbyTests::CountLocalUISounds(World, ArenaLobbyTests::LoadReadyFeedback(bReady)), 1);
				if (bReady)
				{
					const USoundBase* Drums = ArenaLobbyTests::LoadReadyDrums();
					constexpr float BeatSeconds = FArenaLobbyMusicGenerator::BarFrames / (4.0f * FArenaLobbyMusicGenerator::SampleRate);
					Test.TestTrue(TEXT("The Ready drum fill lasts one beat of the lobby music"),
						Drums && FMath::IsNearlyEqual(Drums->GetDuration(), BeatSeconds, 0.001f));
					Test.TestTrue(TEXT("The Ready drum fill uses the UI sound class"),
						Drums && GetPathNameSafe(Drums->GetSoundClass()) == TEXT("/Game/Audio/Classes/UI.UI"));
					Test.TestEqual(TEXT("The Ready click starts one drum fill"), ArenaLobbyTests::CountLocalUISounds(World, Drums), 1);
				}
			}
		};

		if (Step == EStep::Ready)
		{
			Test.TestTrue(TEXT("The lobby uses the expected net mode"),
				World->GetNetMode() == (bHostFromMenu ? NM_ListenServer : NM_Standalone));
			Test.TestTrue(TEXT("Solo player starts as host"), Snapshot.bLocalPlayerIsHost && Snapshot.TotalPlayers == 1);
			PC->ConsoleCommand(Command);
			const FArenaLobbySlotSnapshot* HostSeat = Snapshot.FindSeat(Lobby->GetHostPlayerState());
			if (!Test.TestTrue(TEXT("Command seats a separate host"), HostSeat && HostSeat->bIsHost && !HostSeat->bIsLocalPlayer
				&& !HostSeat->bIsGuest && Snapshot.TotalPlayers == 2 && Snapshot.UnassignedCount == 0))
			{
				return true;
			}
			Test.TestTrue(TEXT("Local row becomes an unready guest"), Row->GetSlotSnapshot().bIsGuest
				&& Row->GetSlotSnapshot().bIsLocalPlayer && !Row->GetSlotSnapshot().bIsReady && !Snapshot.bLocalPlayerIsHost);
			Test.TestTrue(TEXT("Switching to guest shows the unready label"), ArenaLobbyTests::ShowsGuestStatus(Row, false));
			Test.TestTrue(TEXT("Click Ready in the live lobby"), ArenaLobbyTests::InvokeCommonButtonClick(Action));
			Test.TestTrue(TEXT("Guest readiness reaches the authority and row"), Lobby->IsPlayerReady(Local)
				&& Snapshot.bLocalPlayerReady && Row->GetSlotSnapshot().bIsReady);
			Test.TestFalse(TEXT("A ready local guest still cannot start the match"), Mode->TryStartGame(PC));
			PC->ConsoleCommand(TEXT("Arena.UI.Lobby.StartSolo"));
			Test.TestFalse(TEXT("The simulated guest cannot start solo"), Lobby->IsCountingDown());
			CheckClick(true);
			Step = EStep::TryMove;
			return false;
		}

		auto Capture = [View, &Deadline](const TCHAR* FileName, const FVector2D& Size = FVector2D(1920, 1080))
		{
			// Synchronous shader compilation during capture blocks PIE and cannot advance the lobby.
			const double StartedAt = FPlatformTime::Seconds();
			ArenaLobbyTests::CapturePreviewIfRendering(View, FileName, Size);
			Deadline += FPlatformTime::Seconds() - StartedAt;
		};
		UArenaLobbySlotWidget* Destination = Cast<UArenaLobbySlotWidget>(View->GetWidgetFromName(TEXT("Team2Slot2")));
		// NullRHI starts UMG animations but does not advance Slate playback.
		if (FApp::CanEverRender() && (Step == EStep::TryMove || Step == EStep::Move))
		{
			UWidgetAnimation* Sweep = ArenaLobbyTests::FindAnimation(Row, TEXT("ReadySweep"));
			if (Sweep && Row->IsAnimationPlaying(Sweep))
			{
				const float Phase = Row->GetAnimationCurrentTime(Sweep) / Sweep->GetEndTime();
				const float Progress = Step == EStep::TryMove ? Phase : 1.0f - Phase;
				if (Progress < 0.4f)
				{
					return false;
				}
				Test.TestTrue(TEXT("The whole card follows sweep playback"),
					FMath::IsNearlyEqual(ArenaLobbyTests::GetCardScalar(Row, TEXT("ReadyPhase")), Phase, 0.05f));
			}

			const bool bConfirming = Step == EStep::TryMove;
			UWidgetAnimation* Confirmation = ArenaLobbyTests::FindAnimation(View, TEXT("ReadyBurst"));
			const UImage* Image = Cast<UImage>(View->GetWidgetFromName(TEXT("ReadyBurstImage")));
			Test.TestTrue(TEXT("Only Ready shows the local effect"), Confirmation && Image
				&& View->IsAnimationPlaying(Confirmation) == bConfirming && (Image->GetRenderOpacity() > 0.0f) == bConfirming);
			if (bConfirming && Confirmation && Image)
			{
				const UMaterialInstanceDynamic* Material = Cast<UMaterialInstanceDynamic>(Image->GetBrush().GetResourceObject());
				float Phase = 0.0f;
				Test.TestTrue(TEXT("The material follows confirmation playback"), Material
					&& Material->GetScalarParameterValue(TEXT("Phase"), Phase) && Phase > 0.0f
					&& FMath::IsNearlyEqual(Phase, View->GetAnimationCurrentTime(Confirmation) / Confirmation->GetEndTime(), 0.05f));
			}
			if (!bConfirming && FApp::CanEverRenderAudio())
			{
				Test.TestEqual(TEXT("Cancellation leaves no active drum fill"),
					ArenaLobbyTests::CountLocalUISounds(World, ArenaLobbyTests::LoadReadyDrums()), 0);
			}
		}
		if (Step == EStep::TryMove)
		{
			Capture(bHostFromMenu ? TEXT("Lobby_HostedGuestReady.png") : TEXT("Lobby_SoloGuestReady.png"));
			UArenaLobbySlotWidget* Target = bHostFromMenu
				? Cast<UArenaLobbySlotWidget>(View->GetWidgetFromName(TEXT("Team1Slot2"))) : Destination;
			if (!Test.TestTrue(TEXT("A ready guest can click an empty row for help"), ArenaLobbyTests::InvokeCommonButtonClick(Target)))
			{
				return true;
			}
			Test.TestTrue(TEXT("Repeat the same locked seat click"), ArenaLobbyTests::InvokeCommonButtonClick(Target));
			Step = EStep::Notice;
			return false;
		}

		const UCommonActivatableWidgetContainerBase* Modal = Root->GetLayerWidget(FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Modal")));
		UWidgetAnimation* Notice = ArenaLobbyTests::FindAnimation(View, TEXT("SlotTaken"));
		UWidget* Bubble = View->GetWidgetFromName(TEXT("SlotConflictLayer"));
		if (!Test.TestTrue(TEXT("Seat help uses the existing non-interactive layer"), Notice && Bubble
			&& Bubble->GetVisibility() == ESlateVisibility::HitTestInvisible && Modal && Modal->GetNumWidgets() == 0))
		{
			return true;
		}
		if (Step == EStep::Notice)
		{
			if (!Test.TestTrue(TEXT("Repeated clicks play the seat notice"), View->IsAnimationPlaying(Notice)))
			{
				return true;
			}
			if (FApp::CanEverRender() && Bubble->GetRenderOpacity() < 0.95f)
			{
				return false;
			}
			UTextBlock* Message = Cast<UTextBlock>(View->GetWidgetFromName(TEXT("SlotConflictText")));
			Test.TestTrue(TEXT("The bubble explains how to unlock seats"), Message
				&& Message->GetText().EqualTo(NSLOCTEXT("ArenaLobbyWidget", "ReadySeatLockedBody", "Select CANCEL READY to change seats.")));
			Capture(bHostFromMenu ? TEXT("Lobby_LockedSameTeam.png") : TEXT("Lobby_LockedCrossTeam.png"),
				bHostFromMenu ? FVector2D(1280, 720) : FVector2D(1920, 1080));
			// Exercise both natural dismissal and cancellation while the bubble is still visible.
			Step = !bHostFromMenu && FApp::CanEverRender() ? EStep::WaitForDismissal : EStep::Cancel;
			return false;
		}
		if (Step == EStep::WaitForDismissal)
		{
			if (View->IsAnimationPlaying(Notice))
			{
				return false;
			}
			Test.TestEqual(TEXT("The sweep returns to rest"), ArenaLobbyTests::GetCardScalar(Row, TEXT("ReadyPhase")), 0.0f);
			Test.TestTrue(TEXT("The ready frame stays lit after the sweep"), ArenaLobbyTests::ShowsGuestStatus(Row, true));
			const UWidget* Effect = View->GetWidgetFromName(TEXT("ReadyBurstImage"));
			Test.TestTrue(TEXT("The effect returns to rest while the guest stays ready"),
				Effect && FMath::IsNearlyZero(Effect->GetRenderOpacity()));
			UWidget* Status = View->GetWidgetFromName(TEXT("StatusText"));
			Test.TestTrue(TEXT("Lobby status returns without acknowledgement"), FMath::IsNearlyZero(Bubble->GetRenderOpacity())
				&& Status && FMath::IsNearlyEqual(Status->GetRenderOpacity(), 1.0f));
		}
		if (Step != EStep::Move)
		{
			Test.TestTrue(TEXT("Seat help preserves readiness and position"), Lobby->GetSlotOccupant(1, 0) == Local
				&& Snapshot.bLocalPlayerReady && Row->GetSlotSnapshot().bIsReady && Lobby->AreAllPlayersReady());
			Test.TestEqual(TEXT("Cancel Ready remains the default action"), View->GetDesiredFocusTarget(), Cast<UWidget>(Action));
			Test.TestTrue(TEXT("Click Cancel Ready directly"), ArenaLobbyTests::InvokeCommonButtonClick(Action));
			Test.TestFalse(TEXT("Cancellation clears seat help"), View->IsAnimationPlaying(Notice));
			Test.TestTrue(TEXT("Cancellation updates the authority and row"), !Lobby->IsPlayerReady(Local)
				&& !Snapshot.bLocalPlayerReady && !Row->GetSlotSnapshot().bIsReady);
			CheckClick(false);
			Step = EStep::Move;
			return false;
		}

		Capture(bHostFromMenu ? TEXT("Lobby_HostedGuestCancel.png") : TEXT("Lobby_SoloGuestCancel.png"));
		Test.TestTrue(TEXT("Move after cancelling"), ArenaLobbyTests::InvokeCommonButtonClick(Destination));
		Test.TestFalse(TEXT("Vacating a seat interrupts its sweep"), ArenaLobbyTests::IsPlayingSeatAnimation(Row, TEXT("ReadySweep")));
		Test.TestEqual(TEXT("Vacating a seat clears its sweep"), ArenaLobbyTests::GetCardScalar(Row, TEXT("ReadyPhase")), 0.0f);
		Test.TestTrue(TEXT("Guest moves while unready"), Lobby->GetSlotOccupant(2, 2) == Local && !Lobby->IsPlayerReady(Local));
		Test.TestTrue(TEXT("Ready up again in the new seat"), ArenaLobbyTests::InvokeCommonButtonClick(Action) && Lobby->IsPlayerReady(Local));
		UWidgetAnimation* Burst = ArenaLobbyTests::FindAnimation(View, TEXT("ReadyBurst"));
		Test.TestTrue(TEXT("A second confirmation works in the new seat"), Burst && View->IsAnimationPlaying(Burst));

		PC->ConsoleCommand(Command);
		Test.TestFalse(TEXT("Returning to host interrupts confirmation"), Burst && View->IsAnimationPlaying(Burst));
		Test.TestTrue(TEXT("Restoring the host removes only the temporary player"), Lobby->GetHostPlayerState() == Local
			&& Lobby->GetSlotOccupant(2, 2) == Local && Lobby->PlayerArray.Num() == 1 && Lobby->GetOccupiedSeatCount() == 1);
		UWidget* GuestBadge = Destination ? Destination->GetWidgetFromName(TEXT("ReadyBadge")) : nullptr;
		Test.TestFalse(TEXT("Role change stops the guest sweep"), Destination && ArenaLobbyTests::IsPlayingSeatAnimation(Destination, TEXT("ReadySweep")));
		Test.TestTrue(TEXT("Returning to host hides the guest label"), GuestBadge && !GuestBadge->IsVisible());
		Test.TestEqual(TEXT("Returning to host clears the ready frame"), ArenaLobbyTests::GetCardScalar(Destination, TEXT("Confirmed")), 0.0f);
		Test.TestTrue(TEXT("Normal start button stays disabled for a solo host"), Snapshot.bLocalPlayerIsHost && !Action->IsInteractionEnabled() && !Action->GetIsBusy());
		FOutputDeviceNull Output;
		Test.TestTrue(TEXT("The editor console accepts the guest command"),
			IConsoleManager::Get().ProcessUserConsoleInput(Command, Output, GEditor->GetEditorWorldContext().World()));
		Test.TestTrue(TEXT("Re-entry starts unready opposite the new host"), !Snapshot.bLocalPlayerIsHost && !Lobby->IsPlayerReady(Local)
			&& Lobby->GetSlotOccupant(1, 0) == Lobby->GetHostPlayerState() && Action->IsInteractionEnabled());
		Test.TestTrue(TEXT("Re-entry does not retain the previous ready state"), ArenaLobbyTests::ShowsGuestStatus(Destination, false));
		PC->ConsoleCommand(Command);
		Test.TestEqual(TEXT("Repeated toggles leave a single player"), Snapshot.TotalPlayers, 1);
		Test.TestTrue(TEXT("The editor console accepts the solo start command"),
			IConsoleManager::Get().ProcessUserConsoleInput(TEXT("Arena.UI.Lobby.StartSolo"), Output, GEditor->GetEditorWorldContext().World()));
		Test.TestTrue(TEXT("The restored host sees the solo countdown"), Snapshot.bIsCountingDown);
		return true;
	};
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MoveTemp(CheckGuest)));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbySoloGuestTest, "Arena.UI.Lobby.SoloGuest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbySoloGuestTest::RunTest(const FString& Parameters)
{
	return RunSoloGuestTest(*this, false);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyHostedSoloGuestTest, "Arena.UI.Lobby.HostedSoloGuest",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbyHostedSoloGuestTest::RunTest(const FString& Parameters)
{
	return RunSoloGuestTest(*this, true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyReadyRosterTest, "Arena.UI.Lobby.ReadyRoster",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbyReadyRosterTest::RunTest(const FString& Parameters)
{
	if (!GEditor || GEditor->PlayWorld)
	{
		AddError(TEXT("Run in an isolated editor without active PIE."));
		return false;
	}

	FAutomationEditorCommonUtils::LoadMap(TEXT("/Game/Maps/Lobby"));
	const TArray<FNetDriverDefinition> SavedDrivers = GEngine->NetDriverDefinitions;
	FNetDriverDefinition Driver;
	Driver.DefName = NAME_GameNetDriver;
	Driver.DriverClassName = TEXT("/Script/OnlineSubsystemUtils.IpNetDriver");
	Driver.DriverClassNameFallback = Driver.DriverClassName;
	GEngine->NetDriverDefinitions.RemoveAll([](const FNetDriverDefinition& Item) { return Item.DefName == NAME_GameNetDriver; });
	GEngine->NetDriverDefinitions.Add(Driver);

	ULevelEditorPlaySettings* Settings = NewObject<ULevelEditorPlaySettings>();
	Settings->SetPlayNetMode(PIE_ListenServer);
	Settings->SetPlayNumberOfClients(1);
	Settings->SetRunUnderOneProcess(true);
	Settings->SetServerPort(17958);
	Settings->SetClientWindowSize(FIntPoint(1280, 720));
	FRequestPlaySessionParams Request;
	Request.EditorPlaySettings = Settings;
	Request.bAllowOnlineSubsystem = false;
	GEditor->RequestPlaySession(Request);

	auto CheckRoster =
		[this, RequestedGuests = 0, Step = 0, DrumInstanceId = 0u, CheckedPeers = TSet<TWeakObjectPtr<UArenaLobbyWidget>>(),
			Deadline = FPlatformTime::Seconds() + 60.0]() mutable
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				AddError(FString::Printf(TEXT("Timed out waiting for %d lobby guests at step %d"), RequestedGuests, Step));
				return true;
			}

			UArenaLobbyWidget* Host = nullptr;
			TArray<UArenaLobbyWidget*> Guests;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (Context.WorldType != EWorldType::PIE || !World || !World->HasBegunPlay())
				{
					continue;
				}
				APlayerController* PC = World->GetGameInstance()->GetFirstLocalPlayerController();
				UPrimaryGameLayout* Root = PC ? UPrimaryGameLayout::GetPrimaryGameLayout(PC) : nullptr;
				UCommonActivatableWidgetContainerBase* Layer = Root
					? Root->GetLayerWidget(FGameplayTag::RequestGameplayTag(TEXT("UI.Layer.Menu"))) : nullptr;
				UArenaLobbyWidget* View = Layer ? Cast<UArenaLobbyWidget>(Layer->GetActiveWidget()) : nullptr;
				const FArenaLobbySlotSnapshot* LocalSeat = View ? View->GetLobbySnapshot().FindSeat(PC->PlayerState) : nullptr;
				if (!View || !View->IsActivated() || !LocalSeat || !LocalSeat->bIsLocalPlayer)
				{
					return false;
				}
				if (World->GetNetMode() == NM_ListenServer)
				{
					Host = View;
				}
				else if (World->GetNetMode() == NM_Client)
				{
					Guests.Add(View);
				}
			}
			if (!Host || Guests.Num() != RequestedGuests)
			{
				return false;
			}
			if (RequestedGuests == 0)
			{
				// A real client can arrive while the solo host is previewing the ready button.
				Host->GetOwningPlayer()->ConsoleCommand(TEXT("Arena.UI.Lobby.Guest"));
				UArenaMenuNavButton* Action = Cast<UArenaMenuNavButton>(Host->GetWidgetFromName(TEXT("StartGameButton")));
				if (!TestTrue(TEXT("Solo listen host can preview readiness"), !Host->GetLobbySnapshot().bLocalPlayerIsHost
					&& ArenaLobbyTests::InvokeCommonButtonClick(Action) && Host->GetLobbySnapshot().bLocalPlayerReady))
				{
					return true;
				}
				GEditor->RequestLateJoin();
				++RequestedGuests;
				return false;
			}
			if (RequestedGuests == 1)
			{
				const FArenaLobbySnapshot& Local = Host->GetLobbySnapshot();
				if (!TestTrue(TEXT("The first real guest restores the host and releases the temporary seat"),
					Local.bLocalPlayerIsHost && !Local.bLocalPlayerReady && Local.TotalPlayers == 2 && Local.UnassignedCount == 0))
				{
					return true;
				}
				GEditor->RequestLateJoin();
				++RequestedGuests;
				return false;
			}
			Guests.Sort([](const UArenaLobbyWidget& A, const UArenaLobbyWidget& B)
			{
				return A.GetOwningPlayerState()->GetPlayerId() < B.GetOwningPlayerState()->GetPlayerId();
			});

			// Wait for each actual view to converge before the next click. PlayerState pointers are world-local.
			const bool Expected[][2] = { {false, false}, {true, false}, {true, true}, {false, true}, {false, false} };
			UArenaLobbySlotWidget* ActingRow = nullptr;
			for (UArenaLobbyWidget* View : { Host, Guests[0], Guests[1] })
			{
				const FArenaLobbySnapshot& Snapshot = View->GetLobbySnapshot();
				if (Snapshot.TotalPlayers != 3 || Snapshot.bLocalPlayerIsHost != (View == Host)
					|| (View != Host && !Snapshot.bCanUseLobbyAction))
				{
					return false;
				}
				if (Step > 0 && !TestFalse(TEXT("No peer applies the move sent immediately after Ready"),
					Snapshot.Team2Slots[2].bIsOccupied))
				{
					return true;
				}
				for (int32 Index = 0; Index < Guests.Num(); ++Index)
				{
					const int32 PlayerId = Guests[Index]->GetOwningPlayerState()->GetPlayerId();
					const auto MatchesGuest = [PlayerId](const FArenaLobbySlotSnapshot& Seat)
					{
						return Seat.bIsGuest && Seat.PlayerState.IsValid() && Seat.PlayerState->GetPlayerId() == PlayerId;
					};
					const FArenaLobbySlotSnapshot* Seat = Snapshot.Team1Slots.FindByPredicate(MatchesGuest);
					if (!Seat)
					{
						Seat = Snapshot.Team2Slots.FindByPredicate(MatchesGuest);
					}
					if (!Seat || Seat->bIsReady != Expected[Step][Index])
					{
						return false;
					}
					const FName RowName(*FString::Printf(TEXT("Team%dSlot%d"), Seat->TeamId, Seat->SlotIndex));
					UArenaLobbySlotWidget* Row = Cast<UArenaLobbySlotWidget>(View->GetWidgetFromName(RowName));
					if (View == Guests[Step % 2] && Seat->bIsLocalPlayer)
					{
						ActingRow = Row;
					}
					if (!TestTrue(TEXT("Each guest label and card match the replicated seat without waiting for animation"),
						ArenaLobbyTests::ShowsGuestStatus(Row, Seat->bIsReady)))
					{
						return true;
					}
					if (Step > 0 && Index == (Step - 1) % 2 && !CheckedPeers.Contains(View))
					{
						// A different guest who is already ready may still be playing their own confirmation.
						if (Seat->bIsLocalPlayer || !Snapshot.bLocalPlayerReady)
						{
							UWidgetAnimation* Burst = ArenaLobbyTests::FindAnimation(View, TEXT("ReadyBurst"));
							TestTrue(TEXT("Ready confirmation plays only on the acting guest's button"),
								Burst && View->IsAnimationPlaying(Burst) == (Seat->bIsLocalPlayer && Seat->bIsReady));
							if (Seat->bIsReady && FApp::CanEverRenderAudio())
							{
								uint32 PlayingId = 0;
								const int32 Count = ArenaLobbyTests::CountLocalUISounds(View->GetWorld(),
									ArenaLobbyTests::LoadReadyDrums(), &PlayingId);
								// A late confirmation may arrive after the click sound has already ended.
								TestTrue(TEXT("Replication never starts or restarts a drum fill"), Count == 0
									|| (Seat->bIsLocalPlayer && Count == 1 && PlayingId == DrumInstanceId));
							}
						}
						UWidgetAnimation* Sweep = ArenaLobbyTests::FindAnimation(Row, TEXT("ReadySweep"));
						TestTrue(TEXT("Each peer sweeps the changed row in the confirmed direction"),
							Sweep && Row->IsAnimationPlaying(Sweep) && Row->IsAnimationPlayingForward(Sweep) == Seat->bIsReady);
						CheckedPeers.Add(View);
					}
				}
			}

			if (Step == 0)
			{
				Host->GetOwningPlayer()->ConsoleCommand(TEXT("Arena.UI.Lobby.Guest"));
				Guests[0]->GetOwningPlayer()->ConsoleCommand(TEXT("Arena.UI.Lobby.Guest"));
				TestTrue(TEXT("Guest simulation leaves a networked host unchanged"),
					Host->GetLobbySnapshot().bLocalPlayerIsHost && Host->GetLobbySnapshot().TotalPlayers == 3);
			}
			if (Step == 1 && FApp::CanEverRender())
			{
				UArenaMenuNavButton* Button = Cast<UArenaMenuNavButton>(Guests[0]->GetWidgetFromName(TEXT("StartGameButton")));
				UWidgetAnimation* Transition = Button ? ArenaLobbyTests::FindAnimation(Button, TEXT("ActionStateChanged")) : nullptr;
				if (Transition && Button->IsAnimationPlaying(Transition))
				{
					return false;
				}
				UWidget* Label = Button ? Button->GetWidgetFromName(TEXT("TitleText")) : nullptr;
				TestTrue(TEXT("The cancel action returns to full opacity"), Label && FMath::IsNearlyEqual(Label->GetRenderOpacity(), 1.0f));
				ArenaLobbyTests::CapturePreviewIfRendering(Guests[0], TEXT("Lobby_ConfirmedReady.png"));
			}
			if (Step == 2)
			{
				ArenaLobbyTests::CapturePreviewIfRendering(Host, TEXT("Lobby_BothReady.png"), FVector2D(2560, 1080));
			}
			TestEqual(TEXT("Only both ready guests enable Start"), Host->GetLobbySnapshot().bCanUseLobbyAction, Step == 2);
			if (Step == UE_ARRAY_COUNT(Expected) - 1)
			{
				return true;
			}
			UArenaLobbyWidget* Guest = Guests[Step % 2];
#if DO_ENABLE_NET_TEST
			UNetDriver* NetDriver = Guest->GetWorld()->GetNetDriver();
			FPacketSimulationSettings Simulation = NetDriver->PacketSimulationSettings;
			Simulation.PktLag = 150;
			NetDriver->SetPacketSimulationSettings(Simulation);
#endif
			USoundBase* Feedback = ArenaLobbyTests::LoadReadyFeedback(!Expected[Step][Step % 2]);
			TestTrue(TEXT("Feedback uses the UI volume route"), Feedback
				&& GetPathNameSafe(Feedback->GetSoundClass()) == TEXT("/Game/Audio/Classes/UI.UI"));
			UArenaMenuNavButton* Action = Cast<UArenaMenuNavButton>(Guest->GetWidgetFromName(TEXT("StartGameButton")));
			if (!TestTrue(FString::Printf(TEXT("Guest clicks the lobby action at step %d"), Step),
				ArenaLobbyTests::InvokeCommonButtonClick(Action)))
			{
				return true;
			}
			TestTrue(TEXT("Request is pending until replication"), Action->GetIsBusy());
			TestFalse(TEXT("Double click is blocked"), ArenaLobbyTests::InvokeCommonButtonClick(Action));
			UArenaLobbySlotWidget* OpenSeat = Cast<UArenaLobbySlotWidget>(Guest->GetWidgetFromName(TEXT("Team2Slot2")));
			TestTrue(TEXT("An empty seat cannot race a pending ready change"),
				OpenSeat && !OpenSeat->GetSlotSnapshot().bIsOccupied && !OpenSeat->IsInteractionEnabled());
			if (Step == 0)
			{
				// Bypass the disabled row. Both reliable requests arrive in order on the same actor.
				Guest->GetOwningPlayerState<AArenaPlayerState>()->RequestLobbySlot(2, 2);
			}
			if (FApp::CanEverRenderAudio())
			{
				TestEqual(TEXT("The accepted click plays its original UI sound once"),
					ArenaLobbyTests::CountLocalUISounds(Guest->GetWorld(), Feedback), 1);
				if (!Expected[Step][Step % 2])
				{
					TestEqual(TEXT("Ready plays one local drum fill before server confirmation"),
						ArenaLobbyTests::CountLocalUISounds(Guest->GetWorld(), ArenaLobbyTests::LoadReadyDrums(), &DrumInstanceId), 1);
				}
			}
			TestEqual(TEXT("No predicted guest state"), Guest->GetLobbySnapshot().bLocalPlayerReady, Expected[Step][Step % 2]);
			if (Step < 2 && ActingRow)
			{
				TestFalse(TEXT("No sweep before first confirmation"), ArenaLobbyTests::IsPlayingSeatAnimation(ActingRow, TEXT("ReadySweep")));
				UWidgetAnimation* Burst = ArenaLobbyTests::FindAnimation(Guest, TEXT("ReadyBurst"));
				TestFalse(TEXT("A pending request does not confirm early"), Burst && Guest->IsAnimationPlaying(Burst));
			}
			TestTrue(TEXT("The pending click keeps the last confirmed label"),
				ArenaLobbyTests::ShowsGuestStatus(ActingRow, Expected[Step][Step % 2]));
			UWidgetAnimation* Click = ArenaLobbyTests::FindAnimation(Action, TEXT("ActionStateChanged"));
			TestTrue(TEXT("Local feedback starts before replication"), Click && Action->IsAnimationPlaying(Click));
			CheckedPeers.Reset();
			++Step;
			return false;
		};
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MoveTemp(CheckRoster)));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([SavedDrivers]()
	{
		GEngine->NetDriverDefinitions = SavedDrivers;
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyCapacityAndAdmissionTest, "Arena.UI.Lobby.CapacityAndAdmission",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbyCapacityAndAdmissionTest::RunTest(const FString& Parameters)
{
	// Project global GameSession MaxPlayers must remain untouched (lobby-scoped cap only).
	TestEqual(TEXT("Global GameSession CDO MaxPlayers remains 100"), GetDefault<AGameSession>()->MaxPlayers, 100);

	ArenaLobbyTests::FLobbyTestContext Context;
	if (!TestTrue(TEXT("Test context initialized with B_LobbyGameMode"), Context.Initialize()))
	{
		return false;
	}

	ON_SCOPE_EXIT
	{
		Context.Shutdown();
	};

	AArenaLobbyGameMode* LobbyGameMode = Context.World->GetAuthGameMode<AArenaLobbyGameMode>();
	AArenaLobbyGameState* LobbyGameState = Context.World->GetGameState<AArenaLobbyGameState>();
	if (!TestNotNull(TEXT("World has AArenaLobbyGameMode"), LobbyGameMode)
		|| !TestNotNull(TEXT("World has AArenaLobbyGameState"), LobbyGameState))
	{
		return false;
	}

	TestEqual(TEXT("Lobby GameState MaxPlayerCount is 6"), LobbyGameState->GetMaxPlayerCount(), 6);
	if (TestNotNull(TEXT("Lobby GameMode spawned a per-world GameSession"), LobbyGameMode->GameSession.Get()))
	{
		TestEqual(TEXT("Lobby GameSession instance MaxPlayers is capped at 6"), LobbyGameMode->GameSession->MaxPlayers, 6);
	}

	// Remove default unnamed PlayerState spawned with Context.PlayerController before PostLogin.
	if (APlayerState* DefaultPS = Context.PlayerController->PlayerState)
	{
		LobbyGameState->RemovePlayerState(DefaultPS);
		Context.PlayerController->PlayerState = nullptr;
	}

	auto AdmitPlayer = [&](int32 Index, bool bIsHost) -> APlayerController*
	{
		APlayerController* PC = bIsHost ? Context.PlayerController : Context.World->SpawnActor<APlayerController>();
		if (!PC)
		{
			return nullptr;
		}

		AArenaPlayerState* PS = Cast<AArenaPlayerState>(PC->PlayerState);
		if (!PS)
		{
			if (PC->PlayerState)
			{
				LobbyGameState->RemovePlayerState(PC->PlayerState);
				PC->PlayerState->Destroy();
				PC->PlayerState = nullptr;
			}
			PS = Context.World->SpawnActor<AArenaPlayerState>();
			if (!PS)
			{
				return nullptr;
			}
			PC->PlayerState = PS;
			PS->SetOwner(PC);
		}

		PS->SetPlayerId(200 + Index);
		PS->SetPlayerName(FString::Printf(TEXT("Pilot_%d"), Index + 1));
		if (!bIsHost)
		{
			PC->Player = NewObject<UPlayer>(PC);
		}
		if (!LobbyGameState->PlayerArray.Contains(PS))
		{
			LobbyGameState->AddPlayerState(PS);
		}
		LobbyGameMode->PostLogin(PC);
		return PC;
	};

	// Admit Host (1) + 4 Guests = 5 players.
	TArray<APlayerController*> Players;
	for (int32 Index = 0; Index < 5; ++Index)
	{
		APlayerController* PC = AdmitPlayer(Index, Index == 0);
		if (!TestNotNull(FString::Printf(TEXT("Admitted player %d"), Index + 1), PC))
		{
			return false;
		}
		Players.Add(PC);
	}

	TestEqual(TEXT("Host counts toward total lobby occupancy (5/6)"), LobbyGameMode->GetCurrentLobbyOccupancy(), 5);
	TestFalse(TEXT("Lobby with 5 players is not at capacity"), LobbyGameMode->IsLobbyAtCapacity());

	// SpectatorOnly joins are rejected in the lobby even when a slot is open.
	{
		FString SpectatorError;
		LobbyGameMode->PreLogin(TEXT("?SpectatorOnly=1"), TEXT("127.0.0.1"), FUniqueNetIdRepl(), SpectatorError);
		TestEqual(TEXT("SpectatorOnly PreLogin rejected in lobby"), SpectatorError, AArenaLobbyGameMode::GetLobbySpectatorRejectedErrorMessage());
	}

	// Simulate concurrent race for the 6th slot: client #6 passed PreLogin and is Welcomed (loading map).
	{
		UIpNetDriver* FakeNetDriver = NewObject<UIpNetDriver>(Context.World);
		UIpConnection* WelcomedConn = NewObject<UIpConnection>(FakeNetDriver);
		WelcomedConn->Driver = FakeNetDriver;
		WelcomedConn->SetConnectionState(USOCK_Open);
		WelcomedConn->SetClientLoginState(EClientLoginState::Welcomed);
		FakeNetDriver->ClientConnections.Add(WelcomedConn);
		Context.World->SetNetDriver(FakeNetDriver);
		UIpConnection* LosingConn = nullptr;
		ON_SCOPE_EXIT
		{
			ArenaLobbyTests::CleanupMockConnection(WelcomedConn);
			ArenaLobbyTests::CleanupMockConnection(LosingConn);
			FakeNetDriver->ClientConnections.Reset();
			Context.World->SetNetDriver(nullptr);
		};

		TestEqual(TEXT("Welcomed 6th connection counts toward occupancy (6/6)"), LobbyGameMode->GetCurrentLobbyOccupancy(), 6);
		TestTrue(TEXT("Lobby reports full while 6th slot is held by a welcomed connection"), LobbyGameMode->IsLobbyAtCapacity());
		TestFalse(TEXT("The welcomed 6th connection itself is excluded from pending count"), LobbyGameMode->IsLobbyAtCapacity(WelcomedConn));

		// Concurrent 7th client loses the race immediately in PreLogin and Login.
		FString RacePreLoginError;
		LobbyGameMode->PreLogin(TEXT(""), TEXT("127.0.0.2"), FUniqueNetIdRepl(), RacePreLoginError);
		TestEqual(TEXT("Concurrent 7th PreLogin rejected with lobby full"), RacePreLoginError, AArenaLobbyGameMode::GetLobbyFullErrorMessage());

		FString RaceSpectatorError;
		LobbyGameMode->PreLogin(TEXT("?SpectatorOnly=1"), TEXT("127.0.0.2"), FUniqueNetIdRepl(), RaceSpectatorError);
		TestEqual(TEXT("Concurrent 7th SpectatorOnly PreLogin rejected as lobby full"), RaceSpectatorError, AArenaLobbyGameMode::GetLobbyFullErrorMessage());

		LosingConn = NewObject<UIpConnection>(FakeNetDriver);
		LosingConn->Driver = FakeNetDriver;
		LosingConn->SetConnectionState(USOCK_Open);
		FString RaceLoginError;
		APlayerController* RejectedPC = LobbyGameMode->Login(LosingConn, ROLE_AutonomousProxy, TEXT(""), TEXT(""), FUniqueNetIdRepl(), RaceLoginError);
		TestNull(TEXT("Concurrent 7th Login returns null"), RejectedPC);
		TestEqual(TEXT("Concurrent 7th Login reports lobby full"), RaceLoginError, AArenaLobbyGameMode::GetLobbyFullErrorMessage());

		// If the welcomed 6th client drops before sending NMT_Join, the slot is released cleanly.
		WelcomedConn->SetConnectionState(USOCK_Closed);
		TestEqual(TEXT("Closed welcomed connection releases reserved slot"), LobbyGameMode->GetCurrentLobbyOccupancy(), 5);
		FString RetryPreLoginError;
		LobbyGameMode->PreLogin(TEXT(""), TEXT("127.0.0.3"), FUniqueNetIdRepl(), RetryPreLoginError);
		TestTrue(TEXT("Next applicant passes PreLogin once dropped reservation clears"), RetryPreLoginError.IsEmpty());
	}

	// Admit 6th player cleanly.
	APlayerController* SixthPlayer = AdmitPlayer(5, false);
	if (!TestNotNull(TEXT("Admitted 6th player"), SixthPlayer))
	{
		return false;
	}
	Players.Add(SixthPlayer);

	TestEqual(TEXT("Full 3v3 lobby has 6 occupied seats"), LobbyGameState->GetOccupiedSeatCount(), 6);
	TestEqual(TEXT("Full 3v3 lobby occupancy is 6"), LobbyGameMode->GetCurrentLobbyOccupancy(), 6);
	TestTrue(TEXT("Full 3v3 lobby is at capacity"), LobbyGameMode->IsLobbyAtCapacity());

	// Direct-connect 7th player is rejected in PreLogin and Login (normal and SpectatorOnly).
	{
		FString FullPreLoginError;
		LobbyGameMode->PreLogin(TEXT(""), TEXT("127.0.0.7"), FUniqueNetIdRepl(), FullPreLoginError);
		TestEqual(TEXT("7th PreLogin rejected as lobby full"), FullPreLoginError, AArenaLobbyGameMode::GetLobbyFullErrorMessage());

		FString FullSpecError;
		LobbyGameMode->PreLogin(TEXT("?SpectatorOnly=1"), TEXT("127.0.0.7"), FUniqueNetIdRepl(), FullSpecError);
		TestEqual(TEXT("7th SpectatorOnly PreLogin rejected as lobby full"), FullSpecError, AArenaLobbyGameMode::GetLobbyFullErrorMessage());

		UPlayer* SeventhPlayerObj = NewObject<UPlayer>(Context.World);
		FString FullLoginError;
		APlayerController* SeventhPC = LobbyGameMode->Login(SeventhPlayerObj, ROLE_AutonomousProxy, TEXT(""), TEXT(""), FUniqueNetIdRepl(), FullLoginError);
		TestNull(TEXT("7th Login returns null"), SeventhPC);
		TestEqual(TEXT("7th Login reports lobby full"), FullLoginError, AArenaLobbyGameMode::GetLobbyFullErrorMessage());
		TestEqual(TEXT("No 7th PlayerState entered PlayerArray"), LobbyGameState->PlayerArray.Num(), 6);
	}

	// Defensive PostLogin guard: an overflow remote controller is never left unassigned in the lobby.
	{
		APlayerController* OverflowPC = Context.World->SpawnActor<APlayerController>();
		AArenaPlayerState* OverflowPS = OverflowPC ? Cast<AArenaPlayerState>(OverflowPC->PlayerState) : nullptr;
		if (TestNotNull(TEXT("Overflow test PC"), OverflowPC) && TestNotNull(TEXT("Overflow test PS"), OverflowPS))
		{
			OverflowPC->Player = NewObject<UPlayer>(OverflowPC);
			LobbyGameMode->PostLogin(OverflowPC);
			TestFalse(TEXT("Overflow 7th remote player is rejected/destroyed instead of staying unassigned"), IsValid(OverflowPC));
			TestEqual(TEXT("Occupied seat count remains 6 after overflow rejection"), LobbyGameState->GetOccupiedSeatCount(), 6);
			TestEqual(TEXT("PlayerArray remains 6 after overflow rejection"), LobbyGameState->PlayerArray.Num(), 6);
		}
	}

	// When a player leaves, a new applicant can pass PreLogin and take the freed seat.
	APlayerState* LeavingPS = Players[5]->PlayerState;
	LobbyGameMode->Logout(Players[5]);
	LobbyGameState->RemovePlayerState(LeavingPS);
	TestEqual(TEXT("Occupancy drops to 5 after guest leaves"), LobbyGameMode->GetCurrentLobbyOccupancy(), 5);
	TestFalse(TEXT("Lobby is no longer full after guest leaves"), LobbyGameMode->IsLobbyAtCapacity());

	FString RejoinPreLoginError;
	LobbyGameMode->PreLogin(TEXT(""), TEXT("127.0.0.8"), FUniqueNetIdRepl(), RejoinPreLoginError);
	TestTrue(TEXT("New player passes PreLogin after a slot opens"), RejoinPreLoginError.IsEmpty());

	APlayerController* ReplacementPC = AdmitPlayer(6, false);
	TestNotNull(TEXT("Replacement player admitted"), ReplacementPC);
	TestEqual(TEXT("Replacement player fills lobby back to 6 seated"), LobbyGameState->GetOccupiedSeatCount(), 6);
	TestTrue(TEXT("Replacement player received a valid lobby slot"),
		ReplacementPC && LobbyGameState->HasLobbySlot(ReplacementPC->PlayerState));

	// Existing host match start still succeeds.
	int32 StartTravelCalls = 0;
	LobbyGameMode->StartGameTravelOverrideForTesting = [&StartTravelCalls](UWorld*, const FString&)
	{
		++StartTravelCalls;
		return true;
	};
	TestFalse(TEXT("A full room still requires readiness"), LobbyGameMode->TryStartGame(Players[0]));
	for (int32 Index = 1; Index <= 5; ++Index)
	{
		APlayerController* Player = Index == 5 ? ReplacementPC : Players[Index];
		TestTrue(TEXT("Each seated guest can ready up"),
			Player && LobbyGameMode->TrySetLobbyReady(Player->GetPlayerState<AArenaPlayerState>(), true));
	}
	TestTrue(TEXT("Host can still start match on a full 6-player lobby"), LobbyGameMode->TryStartGame(Players[0]));
	LobbyGameMode->FinishCountdownForTesting();
	TestEqual(TEXT("StartGame travel invoked once"), StartTravelCalls, 1);
	LobbyGameMode->StartGameTravelOverrideForTesting = nullptr;

	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyHostCloseAndRecoveryTest, "Arena.UI.Lobby.HostCloseAndClientRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbyHostCloseAndRecoveryTest::RunTest(const FString& Parameters)
{
	// Part 1: Normal guest leave and match start must NOT close the lobby.
	{
		ArenaLobbyTests::FLobbyTestContext Context;
		if (!TestTrue(TEXT("Context 1 initialized"), Context.Initialize()))
		{
			return false;
		}
		ON_SCOPE_EXIT
		{
			Context.Shutdown();
		};

		AArenaLobbyGameMode* LobbyGameMode = Context.World->GetAuthGameMode<AArenaLobbyGameMode>();
		AArenaLobbyGameState* LobbyGameState = Context.World->GetGameState<AArenaLobbyGameState>();
		if (!TestNotNull(TEXT("LobbyGameMode valid"), LobbyGameMode) || !TestNotNull(TEXT("LobbyGameState valid"), LobbyGameState))
		{
			return false;
		}
		if (APlayerState* DefaultPS = Context.PlayerController->PlayerState)
		{
			LobbyGameState->RemovePlayerState(DefaultPS);
			Context.PlayerController->PlayerState = nullptr;
		}

		AArenaPlayerState* HostPS = Context.World->SpawnActor<AArenaPlayerState>();
		HostPS->SetPlayerId(301);
		HostPS->SetPlayerName(TEXT("HostPilot"));
		Context.PlayerController->PlayerState = HostPS;
		HostPS->SetOwner(Context.PlayerController);
		LobbyGameState->AddPlayerState(HostPS);
		LobbyGameMode->PostLogin(Context.PlayerController);

		APlayerController* GuestPC = Context.World->SpawnActor<APlayerController>();
		AArenaPlayerState* GuestPS = Context.World->SpawnActor<AArenaPlayerState>();
		GuestPC->Player = NewObject<UPlayer>(GuestPC);
		GuestPS->SetPlayerId(302);
		GuestPS->SetPlayerName(TEXT("GuestPilot"));
		GuestPC->PlayerState = GuestPS;
		GuestPS->SetOwner(GuestPC);
		LobbyGameState->AddPlayerState(GuestPS);
		LobbyGameMode->PostLogin(GuestPC);

		// Guest cannot close lobby.
		TestFalse(TEXT("Guest TryCloseLobbyByHost rejected"),
			LobbyGameMode->TryCloseLobbyByHost(GuestPC, TSoftObjectPtr<UWorld>()));
		TestFalse(TEXT("Lobby stays open after rejected guest close"), LobbyGameMode->IsLobbyClosed());

		// Guest normal logout does not close lobby or clear host.
		LobbyGameMode->Logout(GuestPC);
		LobbyGameState->RemovePlayerState(GuestPS);
		TestFalse(TEXT("Guest logout does not close lobby"), LobbyGameMode->IsLobbyClosed());
		TestEqual(TEXT("Host remains authoritative after guest logout"), LobbyGameState->GetHostPlayerState(), Cast<APlayerState>(HostPS));

		TestFalse(TEXT("A host cannot start alone"), LobbyGameMode->TryStartGame(Context.PlayerController));
		AArenaPlayerState* Replacement = ArenaLobbyTests::SpawnLobbyPlayer(Context.World, LobbyGameState, TEXT("NewGuest"), 2, 6, 303);
		TestTrue(TEXT("The new guest readies up"), LobbyGameMode->TrySetLobbyReady(Replacement, true));

		// Normal match start + EndPlay (simulating seamless travel out of Lobby) does NOT close lobby.
		LobbyGameMode->StartGameTravelOverrideForTesting = [](UWorld*, const FString&) { return true; };
		TestTrue(TEXT("Host starts match"), LobbyGameMode->TryStartGame(Context.PlayerController));
		LobbyGameMode->FinishCountdownForTesting();
		LobbyGameMode->StartGameTravelOverrideForTesting = nullptr;
		LobbyGameMode->EndPlay(EEndPlayReason::LevelTransition);
		TestFalse(TEXT("Seamless match start EndPlay does not mark lobby closed"), LobbyGameMode->IsLobbyClosed());
	}

	// Part 2: Host confirming exit immediately closes lobby, blocks new joins, disconnects remote clients, and never migrates host.
	{
		ArenaLobbyTests::FLobbyTestContext Context;
		if (!TestTrue(TEXT("Context 2 initialized"), Context.Initialize()))
		{
			return false;
		}
		ON_SCOPE_EXIT
		{
			Context.Shutdown();
		};

		AArenaLobbyGameMode* LobbyGameMode = Context.World->GetAuthGameMode<AArenaLobbyGameMode>();
		AArenaLobbyGameState* LobbyGameState = Context.World->GetGameState<AArenaLobbyGameState>();
		if (!TestNotNull(TEXT("LobbyGameMode valid"), LobbyGameMode) || !TestNotNull(TEXT("LobbyGameState valid"), LobbyGameState))
		{
			return false;
		}
		if (APlayerState* DefaultPS = Context.PlayerController->PlayerState)
		{
			LobbyGameState->RemovePlayerState(DefaultPS);
			Context.PlayerController->PlayerState = nullptr;
		}

		AArenaPlayerState* HostPS = Context.World->SpawnActor<AArenaPlayerState>();
		HostPS->SetPlayerId(401);
		HostPS->SetPlayerName(TEXT("HostPilot"));
		Context.PlayerController->PlayerState = HostPS;
		HostPS->SetOwner(Context.PlayerController);
		LobbyGameState->AddPlayerState(HostPS);
		LobbyGameMode->PostLogin(Context.PlayerController);

		APlayerController* GuestPC = Context.World->SpawnActor<APlayerController>();
		AArenaPlayerState* GuestPS = Context.World->SpawnActor<AArenaPlayerState>();
		GuestPS->SetPlayerId(402);
		GuestPS->SetPlayerName(TEXT("GuestPilot"));
		GuestPC->Player = NewObject<UPlayer>(GuestPC);
		GuestPC->PlayerState = GuestPS;
		GuestPS->SetOwner(GuestPC);
		LobbyGameState->AddPlayerState(GuestPS);
		LobbyGameMode->PostLogin(GuestPC);

		UIpNetDriver* FakeNetDriver = NewObject<UIpNetDriver>(Context.World);
		UIpConnection* GuestConn = NewObject<UIpConnection>(FakeNetDriver);
		GuestConn->Driver = FakeNetDriver;
		GuestConn->SetConnectionState(USOCK_Open);
		GuestConn->SetClientLoginState(EClientLoginState::ReceivedJoin);
		GuestConn->PlayerController = GuestPC;
		UIpConnection* WelcomedConn = NewObject<UIpConnection>(FakeNetDriver);
		WelcomedConn->Driver = FakeNetDriver;
		WelcomedConn->SetConnectionState(USOCK_Open);
		WelcomedConn->SetClientLoginState(EClientLoginState::Welcomed);
		FakeNetDriver->ClientConnections.Add(GuestConn);
		FakeNetDriver->ClientConnections.Add(WelcomedConn);
		Context.World->SetNetDriver(FakeNetDriver);
		ON_SCOPE_EXIT
		{
			ArenaLobbyTests::CleanupMockConnection(GuestConn);
			ArenaLobbyTests::CleanupMockConnection(WelcomedConn);
			FakeNetDriver->ClientConnections.Reset();
			Context.World->SetNetDriver(nullptr);
		};

		int32 HostTravelCount = 0;
		TSoftObjectPtr<UWorld> CapturedFrontEndMap;
		LobbyGameMode->HostCloseTravelOverrideForTesting = [&HostTravelCount, &CapturedFrontEndMap](UWorld*, const TSoftObjectPtr<UWorld>& TargetMap)
		{
			++HostTravelCount;
			CapturedFrontEndMap = TargetMap;
		};

		// If the NULL OSS backend is active, verify TryCloseLobbyByHost dissolves the hosted session cleanly.
		UCommonSessionSubsystem* HostSessionSubsystem = Context.GameInstance->GetSubsystem<UCommonSessionSubsystem>();
		IOnlineSubsystem* ActiveOSS = Online::GetSubsystem(Context.World);
		IOnlineSessionPtr SessionInterface = (ActiveOSS && ActiveOSS->GetSubsystemName() == FName(TEXT("NULL")))
			? ActiveOSS->GetSessionInterface()
			: nullptr;
		const bool bCreatedNullHostedSession = SessionInterface.IsValid() && !SessionInterface->GetNamedSession(NAME_GameSession);
		if (bCreatedNullHostedSession)
		{
			FOnlineSessionSettings HostedSettings;
			HostedSettings.NumPublicConnections = 6;
			HostedSettings.bShouldAdvertise = true;
			HostedSettings.bAllowJoinInProgress = true;
			SessionInterface->CreateSession(0, NAME_GameSession, HostedSettings);
			if (const FNamedOnlineSession* HostedSession = SessionInterface->GetNamedSession(NAME_GameSession))
			{
				TestTrue(TEXT("Created NULL host session reports bHosting=true without manual override"), HostedSession->bHosting);
			}
			TestTrue(TEXT("Test created an active hosted NULL session before closing lobby"),
				HostSessionSubsystem && HostSessionSubsystem->HasActiveSession());
		}
		ON_SCOPE_EXIT
		{
			if (bCreatedNullHostedSession && SessionInterface.IsValid())
			{
				SessionInterface->RemoveNamedSession(NAME_GameSession);
			}
		};

		const TSoftObjectPtr<UWorld> FrontEndMap(FSoftObjectPath(TEXT("/Game/Maps/GameStartupMap.GameStartupMap")));
		TestTrue(TEXT("Host TryCloseLobbyByHost succeeds"), LobbyGameMode->TryCloseLobbyByHost(Context.PlayerController, FrontEndMap));
		TestEqual(TEXT("Host travel invoked once"), HostTravelCount, 1);
		TestEqual(TEXT("Host returns to GameStartupMap"), CapturedFrontEndMap.ToSoftObjectPath().ToString(), FrontEndMap.ToSoftObjectPath().ToString());
		TestTrue(TEXT("LobbyGameMode marked closed"), LobbyGameMode->IsLobbyClosed());
		TestTrue(TEXT("LobbyGameState replicated closed flag set"), LobbyGameState->IsLobbyClosed());
		TestNull(TEXT("HostPlayerState cleared with no host migration"), LobbyGameState->GetHostPlayerState());
		TestEqual(TEXT("Connected guest connection closed immediately"), GuestConn->GetConnectionState(), USOCK_Closed);
		TestEqual(TEXT("In-flight welcomed connection closed immediately"), WelcomedConn->GetConnectionState(), USOCK_Closed);
		if (bCreatedNullHostedSession)
		{
			TestFalse(TEXT("Hosted NULL session dissolved with no residual session"),
				HostSessionSubsystem && HostSessionSubsystem->HasActiveSession());
			TestNull(TEXT("Backend removed NAME_GameSession"), SessionInterface->GetNamedSession(NAME_GameSession));
		}

		// Closed lobby rejects new joins, seat moves, and match starts.
		FString ClosedPreLoginError;
		LobbyGameMode->PreLogin(TEXT(""), TEXT("127.0.0.9"), FUniqueNetIdRepl(), ClosedPreLoginError);
		TestEqual(TEXT("Closed lobby rejects PreLogin with host-left message"), ClosedPreLoginError, AArenaLobbyGameMode::GetLobbyClosedErrorMessage());

		UPlayer* LatePlayerObj = NewObject<UPlayer>(Context.World);
		FString ClosedLoginError;
		TestNull(TEXT("Closed lobby rejects Login"), LobbyGameMode->Login(LatePlayerObj, ROLE_AutonomousProxy, TEXT(""), TEXT(""), FUniqueNetIdRepl(), ClosedLoginError));
		TestEqual(TEXT("Closed lobby Login reports host-left message"), ClosedLoginError, AArenaLobbyGameMode::GetLobbyClosedErrorMessage());

		TestFalse(TEXT("Closed lobby rejects TryStartGame"), LobbyGameMode->TryStartGame(Context.PlayerController));
		TestTrue(TEXT("Closed lobby rejects seat changes"), LobbyGameMode->TryMoveToLobbySlot(GuestPS, 1, 2) == EArenaLobbySeatResult::Rejected);
		TestFalse(TEXT("Repeated TryCloseLobbyByHost is ignored"), LobbyGameMode->TryCloseLobbyByHost(Context.PlayerController, FrontEndMap));

		LobbyGameMode->HostCloseTravelOverrideForTesting = nullptr;
	}

	// Part 3: Client failure translation, direct-connect recovery, abrupt host disconnect, duplicate suppression, and voluntary leave suppression.
	{
		ArenaLobbyTests::FLobbyTestContext Context;
		if (!TestTrue(TEXT("Context 3 initialized"), Context.Initialize()))
		{
			return false;
		}
		ON_SCOPE_EXIT
		{
			Context.Shutdown();
		};

		UCommonSessionSubsystem* SessionSubsystem = Context.GameInstance->GetSubsystem<UCommonSessionSubsystem>();
		UArenaLobbySessionSubsystem* LobbySessionSubsystem = Context.GameInstance->GetSubsystem<UArenaLobbySessionSubsystem>();
		if (!TestNotNull(TEXT("CommonSessionSubsystem initialized"), SessionSubsystem)
			|| !TestNotNull(TEXT("ArenaLobbySessionSubsystem initialized"), LobbySessionSubsystem))
		{
			return false;
		}

		// Direct unit classification checks.
		{
			FOnlineResultInformation FullResult;
			UArenaLobbySessionSubsystem::ClassifyLobbyNetworkFailure(
				nullptr, nullptr, ENetworkFailure::PendingConnectionFailure, AArenaLobbyGameMode::GetLobbyFullErrorMessage(), FullResult);
			TestEqual(TEXT("Lobby full raw reason maps to LobbyFull ErrorId"), FullResult.ErrorId, FString(TEXT("LobbyFull")));
			TestTrue(TEXT("Lobby full body mentions full"), FullResult.ErrorText.ToString().Contains(TEXT("full")));

			FOnlineResultInformation ClosedResult;
			UArenaLobbySessionSubsystem::ClassifyLobbyNetworkFailure(
				Context.World, nullptr, ENetworkFailure::FailureReceived, AArenaLobbyGameMode::GetLobbyClosedErrorMessage(), ClosedResult);
			TestEqual(TEXT("Lobby closed raw reason maps to LobbyClosed ErrorId"), ClosedResult.ErrorId, FString(TEXT("LobbyClosed")));
			TestTrue(TEXT("Lobby closed body mentions host left and closed"),
				ClosedResult.ErrorText.ToString().Contains(TEXT("host")) && ClosedResult.ErrorText.ToString().Contains(TEXT("closed")));

			// Abrupt host disconnect (raw timeout while in Lobby world on a client NetDriver).
			UIpNetDriver* ClientDriver = NewObject<UIpNetDriver>(Context.World);
			UIpConnection* ServerConn = NewObject<UIpConnection>(ClientDriver);
			ServerConn->Driver = ClientDriver;
			ClientDriver->ServerConnection = ServerConn;
			ON_SCOPE_EXIT
			{
				ArenaLobbyTests::CleanupMockConnection(ServerConn);
				ClientDriver->ServerConnection = nullptr;
			};
			FOnlineResultInformation AbruptResult;
			AbruptResult.ErrorId = TEXT("NetworkFailure");
			UArenaLobbySessionSubsystem::ClassifyLobbyNetworkFailure(
				Context.World, ClientDriver, ENetworkFailure::ConnectionTimeout, TEXT("UNetConnection::Tick: Connection TIMED OUT"), AbruptResult);
			TestEqual(TEXT("Abrupt host disconnect in Lobby world maps to LobbyClosed"), AbruptResult.ErrorId, FString(TEXT("LobbyClosed")));

			// Non-lobby world disconnect must NOT be misclassified as LobbyClosed.
			UWorld* NonLobbyWorld = UWorld::CreateWorld(EWorldType::None, false);
			ON_SCOPE_EXIT
			{
				if (NonLobbyWorld)
				{
					NonLobbyWorld->DestroyWorld(false);
				}
			};
			FOnlineResultInformation MatchDisconnectResult;
			MatchDisconnectResult.ErrorId = TEXT("NetworkFailure");
			MatchDisconnectResult.ErrorText = FText::FromString(TEXT("Raw match disconnect"));
			UArenaLobbySessionSubsystem::ClassifyLobbyNetworkFailure(
				NonLobbyWorld, ClientDriver, ENetworkFailure::ConnectionLost, TEXT("Raw match disconnect"), MatchDisconnectResult);
			TestEqual(TEXT("Non-lobby disconnect retains generic NetworkFailure ErrorId"), MatchDisconnectResult.ErrorId, FString(TEXT("NetworkFailure")));
		}

		// Live OnNetworkFailure pipeline: direct-connect client (no OSS session) + duplicate suppression.
		TArray<FOnlineResultInformation> ReceivedFailures;
		const FDelegateHandle FailureHandle = SessionSubsystem->OnSessionConnectionFailureEvent.AddLambda(
			[&ReceivedFailures](const FOnlineResultInformation& Result)
			{
				ReceivedFailures.Add(Result);
			});
		ON_SCOPE_EXIT
		{
			SessionSubsystem->OnSessionConnectionFailureEvent.Remove(FailureHandle);
		};

		FWorldContext* WorldContext = GEngine->GetWorldContextFromWorld(Context.World);
		if (TestNotNull(TEXT("WorldContext exists"), WorldContext))
		{
			UPendingNetGame* PendingNetGame = NewObject<UPendingNetGame>();
			UIpNetDriver* PendingDriver = NewObject<UIpNetDriver>(Context.World);
			PendingDriver->NetDriverName = NAME_PendingNetDriver;
			PendingNetGame->NetDriver = PendingDriver;
			WorldContext->PendingNetGame = PendingNetGame;
			ON_SCOPE_EXIT
			{
				PendingNetGame->NetDriver = nullptr;
				WorldContext->PendingNetGame = nullptr;
			};

			// 1. Direct-connect PendingConnectionFailure with lobby-full reason (no active OSS session).
			GEngine->OnNetworkFailure().Broadcast(nullptr, PendingDriver,
				ENetworkFailure::PendingConnectionFailure, AArenaLobbyGameMode::GetLobbyFullErrorMessage());
			// Duplicate ConnectionLost on the same dying NetDriver/World must be suppressed and not overwrite LobbyFull.
			GEngine->OnNetworkFailure().Broadcast(Context.World, PendingDriver,
				ENetworkFailure::ConnectionLost, TEXT("Your connection to the host has been lost."));

			TestEqual(TEXT("Direct-connect lobby full emits exactly one recovery failure"), ReceivedFailures.Num(), 1);
			if (ReceivedFailures.Num() == 1)
			{
				TestEqual(TEXT("Preserved LobbyFull ErrorId against duplicate ConnectionLost"), ReceivedFailures[0].ErrorId, FString(TEXT("LobbyFull")));
			}
		}

		// 2. Voluntarily leaving guest suppresses unexpected disconnect prompts for that world.
		{
			ReceivedFailures.Reset();
			SessionSubsystem->MarkWorldVoluntarilyLeaving(Context.World);
			UIpNetDriver* ClientDriver = NewObject<UIpNetDriver>(Context.World);
			UIpConnection* ServerConn = NewObject<UIpConnection>(ClientDriver);
			ServerConn->Driver = ClientDriver;
			ClientDriver->ServerConnection = ServerConn;
			ON_SCOPE_EXIT
			{
				ArenaLobbyTests::CleanupMockConnection(ServerConn);
				ClientDriver->ServerConnection = nullptr;
			};
			GEngine->OnNetworkFailure().Broadcast(Context.World, ClientDriver,
				ENetworkFailure::ConnectionLost, TEXT("Your connection to the host has been lost."));
			TestEqual(TEXT("Voluntarily leaving guest emits zero disconnect error dialogs"), ReceivedFailures.Num(), 0);
		}
	}

	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
