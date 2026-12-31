// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/ArenaAbilitySystemComponent.h"
#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "Actor/ArenaRespawnGate.h"
#include "Audio/ArenaLobbyMusicWave.h"
#include "Audio/ArenaMenuMusicSubsystem.h"
#include "Character/ArenaCharacter.h"
#include "CommonUserTypes.h"
#include "Components/CapsuleComponent.h"
#include "Components/TextBlock.h"
#include "Development/ArenaDeveloperSettings.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Player.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/GameplayMessageSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "GameMode/ArenaLobbyGameMode.h"
#include "GameState/ArenaGameState.h"
#include "GameState/ArenaLobbyGameState.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Internationalization/TextLocalizationManager.h"
#include "IpConnection.h"
#include "IpNetDriver.h"
#include "Messages/ArenaVerbMessage.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/OutputDeviceNull.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Player/ArenaPlayerState.h"
#include "PlayInEditorDataTypes.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "System/ArenaLobbySessionSubsystem.h"
#include "Teams/ArenaTeamSubsystem.h"
#include "Templates/Function.h"
#include "Tests/ArenaSpawnGateTests.h"
#include "Tests/AutomationEditorCommon.h"
#include "TimerManager.h"
#include "UI/ArenaLobbyWidget.h"
#include "UI/Widget/ArenaMatchFinaleWidget.h"
#include "UI/Widget/ArenaPreparationWidget.h"
#include "UI/Widget/ArenaTopBarWidget.h"
#include "UObject/UObjectIterator.h"
#include "Widgets/SViewport.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyReadinessTest, "Arena.UI.Lobby.ReadinessAndCountdown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbyReadinessTest::RunTest(const FString& Parameters)
{
	UGameInstance* Instance = NewObject<UGameInstance>(GEngine);
	Instance->InitializeStandalone();
	UWorld* World = Instance->GetWorld();
	const FURL URL(nullptr, TEXT("/Game/Maps/Lobby?listen?game=/Game/Blueprints/Game/GameMode/B_LobbyGameMode.B_LobbyGameMode_C"), TRAVEL_Absolute);
	World->SetGameMode(URL);
	World->InitializeActorsForPlay(URL);
	World->BeginPlay();
	ON_SCOPE_EXIT
	{
		World->EndPlay(EEndPlayReason::Destroyed);
		Instance->Shutdown();
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};

	AArenaLobbyGameMode* Mode = World->GetAuthGameMode<AArenaLobbyGameMode>();
	AArenaLobbyGameState* Lobby = World->GetGameState<AArenaLobbyGameState>();
	if (!TestNotNull(TEXT("Lobby game mode"), Mode) || !TestNotNull(TEXT("Lobby game state"), Lobby))
	{
		return false;
	}

	auto Join = [&](bool bHost) -> AArenaPlayerState*
	{
		APlayerController* Controller = World->SpawnActor<APlayerController>();
		if (!Controller)
		{
			return nullptr;
		}
		if (bHost)
		{
			ULocalPlayer* LocalPlayer = NewObject<ULocalPlayer>(GEngine);
			Instance->AddLocalPlayer(LocalPlayer, FPlatformUserId::CreateFromInternalId(0));
			Controller->SetPlayer(LocalPlayer);
		}
		else
		{
			Controller->Player = NewObject<UPlayer>(Controller);
		}
		AArenaPlayerState* Player = Controller->GetPlayerState<AArenaPlayerState>();
		if (!Player)
		{
			Player = World->SpawnActor<AArenaPlayerState>();
			Controller->PlayerState = Player;
			Player->SetOwner(Controller);
		}
		Mode->PostLogin(Controller);
		return Player;
	};

	// Advance just this world's real timer queue, without a wall-clock wait or a map change.
	const uint64 InitialFrame = GFrameCounter;
	ON_SCOPE_EXIT
	{
		GFrameCounter = InitialFrame;
	};
	auto AdvanceTimers = [World](float Seconds)
	{
		++GFrameCounter;
		World->GetTimerManager().Tick(Seconds);
	};
	AdvanceTimers(0.0f);
	int32 TravelCount = 0;
	bool bAcceptTravel = false;
	Mode->StartGameTravelOverrideForTesting = [&](UWorld*, const FString&)
	{
		++TravelCount;
		return bAcceptTravel;
	};

	AArenaPlayerState* Host = Join(true);
	if (!TestNotNull(TEXT("Host joined"), Host))
	{
		return false;
	}
	APlayerController* HostController = Host->GetPlayerController();
	TestFalse(TEXT("Normal start requires a guest"), Mode->TryStartGame(HostController));
	FOutputDeviceNull Output;
	auto StartSolo = [this, World, &Output]()
	{
		TestTrue(TEXT("Solo start command is registered"),
			IConsoleManager::Get().ProcessUserConsoleInput(TEXT("Arena.UI.Lobby.StartSolo"), Output, World));
	};
	StartSolo();
	constexpr int32 ExpectedCountdownSeconds = 5;
	TestEqual(TEXT("Solo command starts the regular countdown"), Lobby->GetCountdownSecondsRemaining(), ExpectedCountdownSeconds);
	TestFalse(TEXT("Solo countdown does not invent a ready guest"), Lobby->AreAllPlayersReady());
	const uint32 Generation = Lobby->GetCountdownGeneration();
	StartSolo();
	TestEqual(TEXT("A repeated command cannot reset the timer"), Lobby->GetCountdownGeneration(), Generation);
	AdvanceTimers(ExpectedCountdownSeconds - 0.1f);
	TestEqual(TEXT("Solo start waits for the deadline"), TravelCount, 0);
	AdvanceTimers(0.2f);
	TestEqual(TEXT("Solo countdown reaches travel once"), TravelCount, 1);
	TestFalse(TEXT("Refused solo travel rolls back"), Lobby->IsCountingDown() || Mode->IsStartGameRequested()
		|| Host->IsPendingLobbyTeamPreservation());
	TestFalse(TEXT("Solo permission does not survive failure"), Mode->TryStartGame(HostController));
	TravelCount = 0;

	auto WithJoiningClient = [World](TFunctionRef<void(UIpConnection*)> Check)
	{
		UIpNetDriver* Driver = NewObject<UIpNetDriver>(World);
		UIpConnection* Loading = NewObject<UIpConnection>(Driver);
		Loading->Driver = Driver;
		Loading->SetConnectionState(USOCK_Open);
		Loading->SetClientLoginState(EClientLoginState::Welcomed);
		Driver->ClientConnections.Add(Loading);
		World->SetNetDriver(Driver);
		ON_SCOPE_EXIT
		{
			Loading->SetConnectionState(USOCK_Closed);
			Loading->SetClientLoginState(EClientLoginState::CleanedUp);
			Loading->Driver = nullptr;
			Driver->ClientConnections.Reset();
			World->SetNetDriver(nullptr);
		};
		Check(Loading);
	};

	StartSolo();
	TestTrue(TEXT("Solo countdown can be retried"), Lobby->IsCountingDown());
	WithJoiningClient([&](UIpConnection* Loading)
	{
		AdvanceTimers(ExpectedCountdownSeconds + 0.1f);
		TestFalse(TEXT("Expiry rechecks pending connections"), Lobby->IsCountingDown() || TravelCount != 0);
		StartSolo();
		TestFalse(TEXT("An incoming client blocks solo start"), Lobby->IsCountingDown());
		TestTrue(TEXT("Solo start never kicks the incoming client"), Loading->GetConnectionState() == USOCK_Open);
	});

	TestFalse(TEXT("The host has no guest ready flag"), Mode->TrySetLobbyReady(Host, true));
	AArenaPlayerState* Guest = Join(false);
	if (!TestNotNull(TEXT("Guest joined"), Guest))
	{
		return false;
	}
	StartSolo();
	TestFalse(TEXT("Solo command cannot bypass an unready guest"), Lobby->IsCountingDown());
	Mode->StartGame();
	TestFalse(TEXT("Blueprint start cannot bypass guest readiness"), Lobby->IsCountingDown());
	Guest->RequestLobbyReady(true);
	TestTrue(TEXT("Two players including a ready guest suffice"), Lobby->AreAllPlayersReady());
	StartSolo();
	TestFalse(TEXT("Solo command rejects even a ready multiplayer roster"), Lobby->IsCountingDown());
	Guest->RequestLobbyReady(false);
	TestFalse(TEXT("Unready removes eligibility"), Lobby->AreAllPlayersReady());
	Guest->RequestLobbyReady(true);
	Guest->RequestLobbySlot(1, 2);
	TestTrue(TEXT("A ready guest cannot change teams"), Lobby->GetSlotOccupant(2, 0) == Guest
		&& !Lobby->GetSlotOccupant(1, 2) && Guest->GetTeamId() == 2);
	Guest->RequestLobbySlot(2, 1);
	TestTrue(TEXT("A ready guest cannot change rows"), Lobby->GetSlotOccupant(2, 0) == Guest
		&& !Lobby->GetSlotOccupant(2, 1) && Lobby->AreAllPlayersReady());
	TestTrue(TEXT("The seat authority also rejects a direct move"),
		Lobby->TrySeatPlayer(Guest, 1, 1) == EArenaLobbySeatResult::Rejected);
	Host->RequestLobbySlot(1, 2);
	TestTrue(TEXT("A host can move while all guests are ready"), Lobby->GetSlotOccupant(1, 2) == Host);
	Guest->RequestLobbyReady(false);
	Guest->RequestLobbySlot(1, 1);
	TestTrue(TEXT("Cancelling allows team changes"), Lobby->GetSlotOccupant(1, 1) == Guest && !Lobby->IsPlayerReady(Guest));
	Guest->RequestLobbyReady(true);
	AArenaPlayerState* Third = Join(false);
	if (!TestNotNull(TEXT("Third player joined"), Third))
	{
		return false;
	}
	TestFalse(TEXT("A new guest blocks starting"), Mode->TryStartGame(HostController));
	Third->RequestLobbyReady(true);
	TestFalse(TEXT("A ready guest cannot start"), Mode->TryStartGame(Third->GetPlayerController()));
	WithJoiningClient([&](UIpConnection* Loading)
	{
		TestTrue(TEXT("Start uses the seated roster"), Mode->TryStartGame(HostController));
		TestTrue(TEXT("A still-loading connection is rejected"), Loading->GetConnectionState() == USOCK_Closed);
	});
	TestTrue(TEXT("The rejected connection does not cancel"), Lobby->IsCountingDown());
	TestEqual(TEXT("Multiplayer starts with the full countdown"), Lobby->GetCountdownSecondsRemaining(), ExpectedCountdownSeconds);
	TestFalse(TEXT("Countdown is not yet travel"), Mode->IsStartGameRequested());
	TestFalse(TEXT("Repeated start is rejected"), Mode->TryStartGame(HostController));
	Guest->RequestLobbyReady(false);
	Guest->RequestLobbySlot(2, 2);
	TestTrue(TEXT("Readiness stays locked for all players"), Lobby->AreAllPlayersReady());
	TestTrue(TEXT("Slots stay locked"), Lobby->GetSlotOccupant(1, 1) == Guest);
	FString Denial;
	Mode->PreLogin(TEXT(""), TEXT("127.0.0.2"), FUniqueNetIdRepl(), Denial);
	TestEqual(TEXT("PreLogin rejects new arrivals"), Denial, AArenaLobbyGameMode::GetLobbyStartingErrorMessage());
	FOnlineResultInformation Failure;
	UArenaLobbySessionSubsystem::ClassifyLobbyNetworkFailure(World, nullptr, ENetworkFailure::FailureReceived, Denial, Failure);
	TestEqual(TEXT("Countdown denial has a distinct failure reason"), Failure.ErrorId, FString(TEXT("LobbyStarting")));
	Denial.Reset();
	TestNull(TEXT("Login rechecks admission"), Mode->Login(nullptr, ROLE_AutonomousProxy, TEXT(""), TEXT(""), FUniqueNetIdRepl(), Denial));
	TestEqual(TEXT("Login returns the same reason"), Denial, AArenaLobbyGameMode::GetLobbyStartingErrorMessage());

	AdvanceTimers(ExpectedCountdownSeconds - 2.0f);
	Mode->Logout(Third->GetPlayerController());
	TestFalse(TEXT("Three to two cancels the countdown"), Lobby->IsCountingDown());
	TestTrue(TEXT("Remaining guest is still ready"), Lobby->AreAllPlayersReady());
	AdvanceTimers(2.2f);
	TestEqual(TEXT("The old deadline cannot travel"), TravelCount, 0);
	Denial.Reset();
	Mode->PreLogin(TEXT(""), TEXT("127.0.0.2"), FUniqueNetIdRepl(), Denial);
	TestTrue(TEXT("Admission reopens after cancellation"), Denial.IsEmpty());
	Guest->RequestLobbySlot(2, 0);
	TestTrue(TEXT("An aborted countdown keeps ready guests seated"), Lobby->GetSlotOccupant(1, 1) == Guest);
	Guest->RequestLobbyReady(false);
	Guest->RequestLobbySlot(2, 0);
	TestTrue(TEXT("Seat changes reopen after cancelling readiness"), Lobby->GetSlotOccupant(2, 0) == Guest);
	Guest->RequestLobbyReady(true);
	TestTrue(TEXT("Host explicitly starts again"), Mode->TryStartGame(HostController));
	Mode->Logout(Guest->GetPlayerController());
	TestFalse(TEXT("Two to one cancels and removes eligibility"), Lobby->IsCountingDown() || Lobby->AreAllPlayersReady());
	AArenaPlayerState* Replacement = Join(false);
	if (!TestNotNull(TEXT("Replacement joined"), Replacement))
	{
		return false;
	}
	TestFalse(TEXT("Replacement cannot inherit readiness"), Lobby->IsPlayerReady(Replacement));
	Replacement->RequestLobbyReady(true);
	TestTrue(TEXT("A new countdown can start"), Mode->TryStartGame(HostController));
	AdvanceTimers(ExpectedCountdownSeconds - 0.1f);
	TestEqual(TEXT("No early travel"), TravelCount, 0);
	AdvanceTimers(0.2f);
	TestEqual(TEXT("Timer attempts one travel"), TravelCount, 1);
	TestFalse(TEXT("Travel refusal unlocks the lobby"), Lobby->IsCountingDown() || Mode->IsStartGameRequested());
	TestFalse(TEXT("Travel refusal clears team handoff"), Replacement->IsPendingLobbyTeamPreservation());
	bAcceptTravel = true;
	Mode->StartGame();
	AdvanceTimers(ExpectedCountdownSeconds + 0.1f);
	TestEqual(TEXT("Successful retry travels exactly once"), TravelCount, 2);
	TestTrue(TEXT("Travel preserves both teams"), Host->IsPendingLobbyTeamPreservation() && Replacement->IsPendingLobbyTeamPreservation());
	TestFalse(TEXT("No second start during travel"), Mode->TryStartGame(HostController));
	return true;
}

namespace ArenaLobbyFlow
{
	void CheckGates(FAutomationTestBase& Test, AArenaCharacter* Character, int32 TeamId, bool bOpen)
	{
		if (!Test.TestNotNull(TEXT("Spawn gate check has a player character"), Character))
		{
			return;
		}

		int32 Friendly = 0;
		int32 Opposing = 0;
		for (TActorIterator<AArenaRespawnGate> Gate(Character->GetWorld()); Gate; ++Gate)
		{
			const bool bFriendly = Gate->TeamID == TeamId;
			if (bFriendly)
			{
				++Friendly;
			}
			else
			{
				++Opposing;
			}
			Test.TestEqual(TEXT("Gate follows the authoritative phase"), Gate->IsOpen(), bOpen);
			Test.TestEqual(TEXT("Only teammates can pass after opening"),
				Character->GetCapsuleComponent()->GetMoveIgnoreActors().Contains(*Gate), bFriendly && bOpen);
		}
		Test.TestEqual(TEXT("All three home exits are present"), Friendly, 3);
		Test.TestEqual(TEXT("All three enemy exits are present"), Opposing, 3);
	}

	// Sweep the real capsule from inside the closest spawn exit. Keep the same pawn at the barrier until play.
	void ApproachGate(FAutomationTestBase& Test, AArenaCharacter* Character, int32 TeamId, bool bOpen)
	{
		AArenaRespawnGate* Closest = nullptr;
		for (TActorIterator<AArenaRespawnGate> Gate(Character->GetWorld()); Gate; ++Gate)
		{
			if (Gate->TeamID == TeamId && (!Closest || Character->GetDistanceTo(*Gate) < Character->GetDistanceTo(Closest)))
			{
				Closest = *Gate;
			}
		}
		if (!Test.TestNotNull(TEXT("Spawn has a main exit"), Closest))
		{
			return;
		}
		const FVector Direction = (Closest->GetActorLocation() - Character->GetActorLocation()).GetSafeNormal2D();
		const FVector Goal = Closest->GetActorLocation() + Direction * 120.0;
		FHitResult Hit;
		Character->SetActorLocation(Goal, true, &Hit);
		if (bOpen)
		{
			Test.TestTrue(TEXT("The waiting character passes without backing up"), Character->GetActorLocation().Equals(Goal, 2.0));
		}
		else
		{
			Test.TestTrue(TEXT("The closed gate physically stops movement"), Hit.bBlockingHit && Hit.GetActor() == Closest);
		}
	}

	// Exercise the scoring listener with an elimination outside combat. Neither team's stats may change.
	void CheckIgnoredElimination(FAutomationTestBase& Test, UWorld* ServerWorld)
	{
		const AArenaGameState* Game = ServerWorld->GetGameState<AArenaGameState>();
		const UArenaTeamSubsystem* Teams = ServerWorld->GetSubsystem<UArenaTeamSubsystem>();
		if (!Test.TestTrue(TEXT("Two competitors are connected"), Game && Teams && Game->PlayerArray.Num() == 2))
		{
			return;
		}
		AArenaPlayerState* Shooter = CastChecked<AArenaPlayerState>(Game->PlayerArray[0]);
		AArenaPlayerState* Target = CastChecked<AArenaPlayerState>(Game->PlayerArray[1]);
		FArenaVerbMessage Message;
		Message.Verb = FGameplayTag::RequestGameplayTag(TEXT("Arena.Elimination.Message"));
		Message.Instigator = Shooter;
		Message.Target = Target;
		UGameplayMessageSubsystem::Get(ServerWorld).BroadcastMessage(Message.Verb, Message);
		const FGameplayTag Kill = FGameplayTag::RequestGameplayTag(TEXT("Score.Elimination"));
		Test.TestEqual(TEXT("Eliminations outside combat do not score"), Teams->GetTeamTagStackCount(Shooter->GetTeamId(), Kill), 0);
		Test.TestEqual(TEXT("No personal kill outside combat"), Shooter->GetStatTagStackCount(Kill), 0);
		Test.TestEqual(TEXT("No personal death outside combat"), Target->GetStatTagStackCount(FGameplayTag::RequestGameplayTag(TEXT("Score.Death"))), 0);
	}

	bool ShortenMatch(FAutomationTestBase& Test, AArenaGameState* Game)
	{
		for (UActorComponent* Component : Game->GetComponents())
		{
			if (Component && Component->GetClass()->GetFName() == TEXT("B_ArenaDeathMatchScoring_C"))
			{
				FNumericProperty* Clock = FindFProperty<FNumericProperty>(Component->GetClass(), TEXT("CountdownTime"));
				if (!Test.TestTrue(TEXT("Found live battle clock"), Clock && Clock->IsFloatingPoint()))
				{
					return false;
				}
				void* Data = Clock->ContainerPtrToValuePtr<void>(Component);
				Test.TestTrue(TEXT("Preparation did not consume match time"), Clock->GetFloatingPointPropertyValue(Data) >= 147.0);
				// Leave the normal scoring timer, tie resolution, ability waits and server travel in control.
				Clock->SetFloatingPointPropertyValue(Data, 2.0);
				return true;
			}
		}
		Test.AddError(TEXT("Missing TDM scoring component"));
		return false;
	}

	template <typename WidgetType>
	const UWidget* FindHudElement(const UWorld* World, FName Name)
	{
		for (TObjectIterator<WidgetType> Widget; Widget; ++Widget)
		{
			if (Widget->GetWorld() == World && Widget->IsVisible())
			{
				return Widget->GetWidgetFromName(Name);
			}
		}
		return nullptr;
	}

	template <typename WidgetType>
	const UTextBlock* FindLabel(const UWorld* World, FName Name)
	{
		return Cast<UTextBlock>(FindHudElement<WidgetType>(World, Name));
	}

	void CheckGoalVisibility(FAutomationTestBase& Test, const UWorld* World, bool bVisible)
	{
		for (FName Name : { FName(TEXT("BlueGoalTextFacing")), FName(TEXT("RedGoalTextFacing")) })
		{
			const UWidget* Goal = FindHudElement<UArenaTopBarWidget>(World, Name);
			if (Test.TestNotNull(*Name.ToString(), Goal))
			{
				Test.TestEqual(TEXT("Score targets are only visible after preparation"), Goal->IsVisible(), bVisible);
			}
		}
	}

	void CheckStartClock(FAutomationTestBase& Test, const UWorld* World, int32 Seconds)
	{
		if (!FApp::CanEverRender())
		{
			return;
		}

		const UTextBlock* Clock = FindLabel<UArenaTopBarWidget>(World, TEXT("ClockText"));
		const UWidget* Center = FindHudElement<UArenaPreparationWidget>(World, TEXT("CenterCountdown"));
		const UTextBlock* Number = FindLabel<UArenaPreparationWidget>(World, TEXT("SecondsText"));
		if (!Test.TestNotNull(TEXT("Top clock"), Clock) || !Test.TestNotNull(TEXT("Center countdown"), Center)
			|| !Test.TestNotNull(TEXT("Center number"), Number))
		{
			return;
		}
		Test.TestEqual(TEXT("Top clock follows the preparation deadline"), Clock->GetText().ToString(), FString::Printf(TEXT("0:%02d"), Seconds));
		const bool bAnnouncing = FMath::IsWithinInclusive(Seconds, 1, 10);
		Test.TestEqual(TEXT("Only the final ten seconds are announced"), Center->IsVisible(), bAnnouncing);
		if (bAnnouncing)
		{
			Test.TestEqual(TEXT("Center number matches the clock"), Number->GetText().ToString(), FString::FromInt(Seconds));
		}
	}

	void CheckLanguageSwitch(FAutomationTestBase& Test, const UWorld* World, bool bResults)
	{
		FTextLocalizationManager& Localization = FTextLocalizationManager::Get();
		if (!FApp::CanEverRender() || Localization.IsGameLocalizationPreviewEnabled())
		{
			return;
		}

		// Check the same, already displayed widgets before and after changing languages.
		const UTextBlock* Message = bResults ? FindLabel<UArenaMatchFinaleWidget>(World, TEXT("StatsCountdownLabel")) : nullptr;
		const UTextBlock* Label = bResults ? FindLabel<UArenaMatchFinaleWidget>(World, TEXT("ReportOrangeTeam"))
			: FindLabel<UArenaTopBarWidget>(World, TEXT("ClockLabel"));
		if (!Test.TestNotNull(TEXT("Live match label"), Label) || (bResults && !Test.TestNotNull(TEXT("Live results prompt"), Message)))
		{
			return;
		}
		const UTextBlock* Personal = bResults ? FindLabel<UArenaMatchFinaleWidget>(World, TEXT("PersonalTitle")) : nullptr;
		const UTextBlock* Highlights = bResults ? FindLabel<UArenaMatchFinaleWidget>(World, TEXT("HighlightsTitle")) : nullptr;
		Localization.EnableGameLocalizationPreview(TEXT("zh-Hans"));
		Localization.WaitForAsyncTasks();
		if (bResults)
		{
			Test.TestTrue(TEXT("Both report titles switch to Chinese"), Personal && Highlights
				&& Personal->GetText().ToString() == TEXT("\u4e2a\u4eba\u6218\u62a5") && Highlights->GetText().ToString() == TEXT("\u5168\u573a\u9ad8\u5149"));
			Test.TestEqual(TEXT("Prompt switches to Chinese"), Message->GetText().ToString().TrimStartAndEnd(),
				FString(TEXT("\u8fd4\u56de\u5927\u5385\u8fd8\u5269")));
		}
		Test.TestEqual(TEXT("Label switches to Chinese"), Label->GetText().ToString(),
			FString(bResults ? TEXT("\u6a59\u961f") : TEXT("\u5f00\u8d5b\u5012\u8ba1\u65f6")));

		Localization.DisableGameLocalizationPreview();
		Localization.WaitForAsyncTasks();
		if (bResults)
		{
			Test.TestTrue(TEXT("Both report titles switch back to English"), Personal && Highlights
				&& Personal->GetText().ToString() == TEXT("PERSONAL REPORT") && Highlights->GetText().ToString() == TEXT("MATCH HIGHLIGHTS"));
			Test.TestEqual(TEXT("Prompt switches back to English"), Message->GetText().ToString().TrimStartAndEnd(),
				FString(TEXT("BACK TO LOBBY IN")));
		}
		Test.TestEqual(TEXT("Label switches back to English"), Label->GetText().ToString(),
			FString(bResults ? TEXT("ORANGE") : TEXT("STARTS IN")));
	}

	void Capture(FAutomationTestBase& Test, UWorld* World, const FString& Name)
	{
		if (!FApp::CanEverRender() || !FParse::Param(FCommandLine::Get(), TEXT("ArenaFlowScreens")))
		{
			return;
		}
		UGameViewportClient* Client = World->GetGameViewport();
		const TSharedPtr<SViewport> Viewport = Client ? Client->GetGameViewportWidget() : nullptr;
		TArray<FColor> Pixels;
		FIntVector Size = FIntVector::ZeroValue;
		if (!Viewport || !FSlateApplication::Get().TakeScreenshot(Viewport.ToSharedRef(), Pixels, Size))
		{
			Test.AddError(TEXT("Could not capture match flow viewport"));
			return;
		}
		for (FColor& Pixel : Pixels)
		{
			Pixel.A = 255;
		}
		TArray64<uint8> Data;
		FImageUtils::PNGCompressImageArray(Size.X, Size.Y, Pixels, Data);
		const FString Path = FPaths::ProjectSavedDir() / TEXT("Automation/GameFlow") / (Name + TEXT(".png"));
		Test.TestTrue(TEXT("Saved match flow viewport"), FFileHelper::SaveArrayToFile(Data, *Path));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyReadyNetworkTest, "Arena.UI.Lobby.ReadinessNetwork",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ProductFilter)

bool FArenaLobbyReadyNetworkTest::RunTest(const FString& Parameters)
{
	if (!GEditor || GEditor->PlayWorld)
	{
		AddError(TEXT("Run in an isolated editor without active PIE."));
		return false;
	}
	FAutomationEditorCommonUtils::LoadMap(TEXT("/Game/Maps/Lobby"));
	const UWorld* Map = GEditor->GetEditorWorldContext().World();
	if (!TestTrue(TEXT("Loaded the lobby map"), Map && Map->GetOutermost()->GetName() == TEXT("/Game/Maps/Lobby")))
	{
		return false;
	}

	IConsoleVariable* SeamlessPIE = IConsoleManager::Get().FindConsoleVariable(TEXT("net.AllowPIESeamlessTravel"));
	if (!TestTrue(TEXT("The project keeps room connections during PIE travel"), SeamlessPIE && SeamlessPIE->GetBool()))
	{
		return false;
	}
	const bool bSavedFullFlow = GetDefault<UArenaDeveloperSettings>()->bTestFullGameFlowInPIE;
	// Even the fast PIE setting must not skip preparation when the host starts from a lobby.
	GetMutableDefault<UArenaDeveloperSettings>()->bTestFullGameFlowInPIE = false;
	const TArray<FNetDriverDefinition> SavedDrivers = GEngine->NetDriverDefinitions;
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
	Settings->SetServerPort(17957);
	const FIntPoint Size(1280, 720);
	Settings->SetClientWindowSize(Size);
	if (FParse::Param(FCommandLine::Get(), TEXT("ArenaFlowScreens")))
	{
		// PIE uses a separate, previously saved window size for the primary player.
		Settings->NewWindowWidth = Size.X;
		Settings->NewWindowHeight = Size.Y;
	}
	FRequestPlaySessionParams Request;
	Request.EditorPlaySettings = Settings;
	Request.bAllowOnlineSubsystem = false;
	GEditor->RequestPlaySession(Request);

	enum class EStage : uint8 { Join, Ready, Cancel, ReadyAgain, Countdown, Locked, Travel, Warmup, AtGate, Open, Finale, Return };
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
		[this, Stage = EStage::Join, Deadline = FPlatformTime::Seconds() + 190.0, HostTeam = 0, GuestTeam = 0,
			Started = 0.0, WaitingHost = TWeakObjectPtr<AArenaCharacter>(), WaitingGuest = TWeakObjectPtr<AArenaCharacter>(),
			NextClockCheck = 11, SeenStage = EArenaMatchFinaleStage::None]() mutable
		{
			if (FPlatformTime::Seconds() > Deadline)
			{
				AddError(FString::Printf(TEXT("Lobby network test timed out at stage %d"), static_cast<int32>(Stage)));
				return true;
			}
			UWorld* ServerWorld = nullptr;
			UWorld* ClientWorld = nullptr;
			for (const FWorldContext& Context : GEngine->GetWorldContexts())
			{
				UWorld* World = Context.World();
				if (Context.WorldType != EWorldType::PIE || !World || !World->HasBegunPlay())
				{
					continue;
				}
				if (World->GetNetMode() == NM_ListenServer)
				{
					ServerWorld = World;
				}
				else if (World->GetNetMode() == NM_Client)
				{
					ClientWorld = World;
				}
			}
			if (!ServerWorld || !ClientWorld)
			{
				return false;
			}
			auto CheckMusic = [this, ServerWorld, ClientWorld](bool bReady)
			{
				if (!FApp::CanEverRenderAudio())
				{
					return;
				}
				for (UWorld* World : { ServerWorld, ClientWorld })
				{
					const UArenaMenuMusicSubsystem* Music = World->GetGameInstance()->GetSubsystem<UArenaMenuMusicSubsystem>();
					const FArenaLobbyMusicGenerator* Mix = Music ? Music->LobbyGenerator.Get() : nullptr;
					TestTrue(World == ServerWorld ? TEXT("Host music follows all-ready") : TEXT("Guest music follows personal readiness"),
						Mix && Mix->bRequestedReady.load() == bReady);
				}
			};
			using namespace ArenaLobbyFlow;
			if (Stage == EStage::Finale)
			{
				AArenaGameState* Game = ClientWorld->GetGameState<AArenaGameState>();
				if (Game && Game->GetMatchFinaleStage() > SeenStage && Game->GetMatchFinaleStageElapsedSeconds() > 2.8f)
				{
					TestEqual(TEXT("Every results stage is shown in order"), static_cast<int32>(Game->GetMatchFinaleStage()),
						static_cast<int32>(SeenStage) + 1);
					SeenStage = Game->GetMatchFinaleStage();
					TestTrue(TEXT("Time expiry resolves the scoreless match as a draw"),
						Game->GetMatchFinaleData().bActive && Game->GetMatchFinaleData().WinningTeamId == 0);
					Capture(*this, ClientWorld, UEnum::GetValueAsString(SeenStage).Replace(TEXT("EArenaMatchFinaleStage::"), TEXT("")));
					if (SeenStage == EArenaMatchFinaleStage::PlayerStats)
					{
						const float StatsDuration = Game->GetMatchFinaleStageElapsedSeconds() + Game->GetMatchFinaleStageRemainingSeconds();
						TestEqual(TEXT("The personal report lasts ten seconds"), StatsDuration, 10.0f, 0.01f);
						TestEqual(TEXT("The two report pages share a continuous twenty-second countdown"),
							StatsDuration + Game->GetMatchFinaleData().LobbyReturnSeconds, 20.0f, 0.01f);
						CheckLanguageSwitch(*this, ClientWorld, true);
					}
					else if (SeenStage == EArenaMatchFinaleStage::NextMatch)
					{
						TestEqual(TEXT("Match highlights fill the last ten seconds before returning to the lobby"),
							Game->GetMatchFinaleStageElapsedSeconds() + Game->GetMatchFinaleStageRemainingSeconds(), 10.0f, 0.01f);
						CheckIgnoredElimination(*this, ServerWorld);
						Stage = EStage::Return;
					}
				}
				return false;
			}
			if (Stage >= EStage::Travel && Stage <= EStage::Open)
			{
				const UArenaGamePhaseSubsystem* Phases = ServerWorld->GetSubsystem<UArenaGamePhaseSubsystem>();
				AArenaGameState* Match = ServerWorld->GetGameState<AArenaGameState>();
				AArenaGameState* Replica = ClientWorld->GetGameState<AArenaGameState>();
				if (!Phases || !Match || !ServerWorld->GetMapName().EndsWith(TEXT("PVP_Resize_and_Design")))
				{
					return false;
				}
				if (Stage == EStage::Travel && Match->IsPreparingForMatch())
				{
					TestTrue(TEXT("Lobby entry starts the full 30-second preparation"), Match->GetPreparationSecondsRemaining() == 30
						&& Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Warmup"))));
					Started = Match->GetServerWorldTimeSeconds();
					Stage = EStage::Warmup;
				}
				APlayerController* HostPC = ServerWorld->GetGameInstance()->GetFirstLocalPlayerController();
				APlayerController* GuestPC = ClientWorld->GetGameInstance()->GetFirstLocalPlayerController();
				AArenaCharacter* HostPawn = HostPC ? HostPC->GetPawn<AArenaCharacter>() : nullptr;
				AArenaCharacter* GuestPawn = GuestPC ? GuestPC->GetPawn<AArenaCharacter>() : nullptr;
				if (!Replica || !HostPawn || !GuestPawn || !ClientWorld->GetMapName().EndsWith(TEXT("PVP_Resize_and_Design")))
				{
					return false;
				}
				if (Stage == EStage::Warmup && Match->GetPreparationSecondsRemaining() <= 20)
				{
					TestTrue(TEXT("The remote HUD shares the server clock"), Replica->IsPreparingForMatch()
						&& FMath::Abs(Match->GetPreparationSecondsRemaining() - Replica->GetPreparationSecondsRemaining()) <= 1);
					TestFalse(TEXT("Both sides must wait to attack"), UArenaAbilitySystemComponent::CanUseCombatInput(HostPawn)
						|| UArenaAbilitySystemComponent::CanUseCombatInput(GuestPawn));
					CheckGates(*this, HostPawn, HostTeam, false);
					CheckGates(*this, GuestPawn, GuestTeam, false);
					if (FApp::CanEverRender())
					{
						CheckGoalVisibility(*this, ServerWorld, false);
						CheckGoalVisibility(*this, ClientWorld, false);
					}
					Capture(*this, ServerWorld, TEXT("PrepareHost"));
					Capture(*this, ClientWorld, TEXT("PrepareGuest"));
					CheckLanguageSwitch(*this, ClientWorld, false);
					CheckIgnoredElimination(*this, ServerWorld);
					GuestPawn->GetArenaAbilitySystemComponent()->AbilityInputTagPressed(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Primary")));
					WaitingHost = HostPawn;
					WaitingGuest = GuestPawn;
					ApproachGate(*this, HostPawn, HostTeam, false);
					Stage = EStage::AtGate;
				}
				// Sample between second boundaries so replication and Slate have both updated.
				if (Stage == EStage::AtGate && NextClockCheck > 0 && Replica->IsPreparingForMatch()
					&& Match->GetServerWorldTimeSeconds() - Started >= 30.35 - NextClockCheck)
				{
					CheckStartClock(*this, ServerWorld, NextClockCheck);
					CheckStartClock(*this, ClientWorld, NextClockCheck);
					if (NextClockCheck == 10)
					{
						Capture(*this, ClientWorld, TEXT("CountdownTen"));
					}
					else if (NextClockCheck == 4)
					{
						Capture(*this, ClientWorld, TEXT("Countdown"));
					}
					--NextClockCheck;
				}
				if (!Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing"))))
				{
					return false;
				}
				const double Elapsed = Match->GetServerWorldTimeSeconds() - Started;
				if (Stage != EStage::Open)
				{
					TestTrue(TEXT("Combat starts at 30 seconds"), Stage == EStage::AtGate && FMath::IsNearlyEqual(Elapsed, 30.0, 0.5));
					TestFalse(TEXT("Preparation ends when combat begins"), Match->IsPreparingForMatch());
					CheckGates(*this, HostPawn, HostTeam, true);
					Stage = EStage::Open;
				}
				if (!Replica->HasLocalPlayPhaseStarted() || Elapsed < 30.5)
				{
					return false;
				}
				TestTrue(TEXT("Both players wait for the gate and stay on the same pawn"),
					WaitingHost.Get() == HostPawn && WaitingGuest.Get() == GuestPawn);
				TestEqual(TEXT("Every second from 11 to 1 was sampled before combat"), NextClockCheck, 0);
				TestTrue(TEXT("Server and client can attack after the start"), UArenaAbilitySystemComponent::CanUseCombatInput(HostPawn)
					&& UArenaAbilitySystemComponent::CanUseCombatInput(GuestPawn));
				UArenaAbilitySystemComponent* GuestASC = GuestPawn->GetArenaAbilitySystemComponent();
				TestFalse(TEXT("Holding attack before the start cannot fire when the doors open"), GuestASC->IsUsingItemAbility());
				GuestASC->AbilityInputTagReleased(FGameplayTag::RequestGameplayTag(TEXT("InputTag.Grenade.Primary")));
				CheckGates(*this, GuestPawn, GuestTeam, true);
				if (FApp::CanEverRender())
				{
					for (UWorld* World : { ServerWorld, ClientWorld })
					{
						CheckGoalVisibility(*this, World, true);
						for (TObjectIterator<UArenaPreparationWidget> Widget; Widget; ++Widget)
						{
							if (Widget->GetWorld() == World)
							{
								TestFalse(TEXT("The start announcement leaves the viewport at combat"), Widget->IsInViewport());
							}
						}
					}
				}
				Capture(*this, ClientWorld, TEXT("Open"));
				ApproachGate(*this, HostPawn, HostTeam, true);
				auto CheckMatchPlayer = [this](UWorld* MatchWorld, int32 ExpectedTeam)
				{
					const UArenaMenuMusicSubsystem* Music = MatchWorld->GetGameInstance()->GetSubsystem<UArenaMenuMusicSubsystem>();
					TestTrue(TEXT("Match does not retain the lobby mix"), Music && !Music->LobbyGenerator);
					const APlayerController* Controller = MatchWorld->GetGameInstance()->GetFirstLocalPlayerController();
					const AArenaPlayerState* Player = Controller ? Controller->GetPlayerState<AArenaPlayerState>() : nullptr;
					TestTrue(TEXT("Both players are present"), MatchWorld->GetGameState() && MatchWorld->GetGameState()->PlayerArray.Num() == 2);
					TestTrue(TEXT("Local player retains the lobby team"), Player && Player->GetTeamId() == ExpectedTeam);
				};
				CheckMatchPlayer(ServerWorld, HostTeam);
				CheckMatchPlayer(ClientWorld, GuestTeam);
				Stage = EStage::Finale;
				return !ShortenMatch(*this, Match);
			}
			AArenaLobbyGameState* Server = ServerWorld->GetGameState<AArenaLobbyGameState>();
			AArenaLobbyGameState* Client = ClientWorld->GetGameState<AArenaLobbyGameState>();
			if (!Server || !Client || !Server->GetHostPlayerState() || !Client->GetHostPlayerState()
				|| Client->GetOccupiedSeatCount() != 2 || Server->GetOccupiedSeatCount() != 2)
			{
				return false;
			}
			APlayerController* Local = Client->GetWorld()->GetFirstPlayerController();
			AArenaPlayerState* Guest = Local ? Local->GetPlayerState<AArenaPlayerState>() : nullptr;
			AArenaLobbyGameMode* Mode = Server->GetWorld()->GetAuthGameMode<AArenaLobbyGameMode>();
			if (!Guest || !Client->HasLobbySlot(Guest) || !Mode)
			{
				return false;
			}
			if (Stage == EStage::Return)
			{
				if (ClientWorld->GetTimeSeconds() < 2.0 || ServerWorld->IsInSeamlessTravel() || ClientWorld->IsInSeamlessTravel())
				{
					return false;
				}
				TestEqual(TEXT("The host keeps the lobby"), Server->GetHostPlayerState(), ServerWorld->GetFirstPlayerController()->PlayerState.Get());
				TestTrue(TEXT("Lobby teams survive both trips"),
					Guest->GetTeamId() == GuestTeam && CastChecked<AArenaPlayerState>(Server->GetHostPlayerState())->GetTeamId() == HostTeam);
				TestFalse(TEXT("Lobby comes back idle"), Server->AreAllPlayersReady() || Client->IsPlayerReady(Guest) || Client->IsCountingDown());
				for (UWorld* World : {ServerWorld, ClientWorld})
				{
					int32 LobbyCount = 0;
					for (TObjectIterator<UArenaLobbyWidget> Widget; Widget; ++Widget)
					{
						if (Widget->GetWorld() == World && Widget->IsActivated())
						{
							++LobbyCount;
						}
					}
					TestEqual(TEXT("Lobby UI reopens once per player"), LobbyCount, 1);
				}
				Capture(*this, ClientWorld, TEXT("Lobby"));
				return true;
			}
			if (Stage == EStage::Join)
			{
				TestFalse(TEXT("Host waits for remote ready"), Server->AreAllPlayersReady());
				Local->ConsoleCommand(TEXT("Arena.UI.Lobby.StartSolo"));
				Server->GetHostPlayerState()->GetPlayerController()->ConsoleCommand(TEXT("Arena.UI.Lobby.StartSolo"));
				TestFalse(TEXT("Neither side can start solo with a remote guest"), Server->IsCountingDown());
				CheckMusic(false);
				Guest->RequestLobbyReady(true);
				// Same actor, reliable order. Bypass the UI to exercise the authority before replication.
				Guest->RequestLobbySlot(1, 2);
				Stage = EStage::Ready;
			}
			else if (Stage == EStage::Ready && Server->AreAllPlayersReady() && Client->IsPlayerReady(Guest))
			{
				CheckMusic(true);
				TestTrue(TEXT("A move sent immediately after ready is rejected on both peers"),
					!Server->GetSlotOccupant(1, 2) && !Client->GetSlotOccupant(1, 2) && Client->GetSlotOccupant(2, 0) == Guest);
				Guest->RequestLobbyReady(false);
				Stage = EStage::Cancel;
			}
			else if (Stage == EStage::Cancel && !Server->AreAllPlayersReady() && !Client->IsPlayerReady(Guest))
			{
				CheckMusic(false);
				Guest->RequestLobbyReady(true);
				Stage = EStage::ReadyAgain;
			}
			else if (Stage == EStage::ReadyAgain && Server->AreAllPlayersReady() && Client->IsPlayerReady(Guest))
			{
				CheckMusic(true);
				HostTeam = CastChecked<AArenaPlayerState>(Server->GetHostPlayerState())->GetTeamId();
				GuestTeam = Guest->GetTeamId();
				if (!TestTrue(TEXT("Host starts after replicated readiness"), Mode->TryStartGame(Server->GetHostPlayerState()->GetPlayerController())))
				{
					return true;
				}
				Stage = EStage::Countdown;
			}
			else if (Stage == EStage::Countdown && Client->IsCountingDown())
			{
				TestTrue(TEXT("Both worlds share the countdown"), Server->IsCountingDown()
					&& FMath::Abs(Server->GetCountdownSecondsRemaining() - Client->GetCountdownSecondsRemaining()) <= 1);
				TestFalse(TEXT("No travel on start"), Mode->IsStartGameRequested());
				Guest->RequestLobbyReady(false);
				Guest->RequestLobbySlot(1, 2);
				Stage = EStage::Locked;
			}
			else if (Stage == EStage::Locked && Client->GetCountdownSecondsRemaining() <= 2)
			{
				TestTrue(TEXT("Server rejects late cancellation"), Server->AreAllPlayersReady() && Client->IsPlayerReady(Guest));
				TestTrue(TEXT("Server rejects late moves"), !Server->GetSlotOccupant(1, 2) && !Client->GetSlotOccupant(1, 2));
				TestFalse(TEXT("No premature travel"), Mode->IsStartGameRequested());
				CheckMusic(true);
				Stage = EStage::Travel;
			}
			return false;
		}));
	ADD_LATENT_AUTOMATION_COMMAND(FEndPlayMapCommand());
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([SavedDrivers, bSavedFullFlow]()
	{
		GEngine->NetDriverDefinitions = SavedDrivers;
		GetMutableDefault<UArenaDeveloperSettings>()->bTestFullGameFlowInPIE = bSavedFullFlow;
		return true;
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
