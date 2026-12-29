// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/Phases/ArenaGamePhaseSubsystem.h"
#include "Audio/ArenaLobbyMusicWave.h"
#include "Audio/ArenaMenuMusicSubsystem.h"
#include "CommonUserTypes.h"
#include "Development/ArenaDeveloperSettings.h"
#include "Editor.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Player.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameMode/ArenaLobbyGameMode.h"
#include "GameState/ArenaLobbyGameState.h"
#include "HAL/IConsoleManager.h"
#include "IpConnection.h"
#include "IpNetDriver.h"
#include "Misc/App.h"
#include "Misc/AutomationTest.h"
#include "Misc/OutputDeviceNull.h"
#include "Misc/ScopeExit.h"
#include "PlayInEditorDataTypes.h"
#include "Player/ArenaPlayerState.h"
#include "Settings/LevelEditorPlaySettings.h"
#include "System/ArenaLobbySessionSubsystem.h"
#include "Templates/Function.h"
#include "Tests/AutomationEditorCommon.h"
#include "TimerManager.h"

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
	TestTrue(TEXT("Solo command starts the regular countdown"), Lobby->GetCountdownSecondsRemaining() == 10);
	TestFalse(TEXT("Solo countdown does not invent a ready guest"), Lobby->AreAllPlayersReady());
	const uint32 Generation = Lobby->GetCountdownGeneration();
	StartSolo();
	TestEqual(TEXT("A repeated command cannot reset the timer"), Lobby->GetCountdownGeneration(), Generation);
	AdvanceTimers(9.5f);
	TestEqual(TEXT("Solo start waits for the deadline"), TravelCount, 0);
	AdvanceTimers(0.6f);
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
		AdvanceTimers(10.1f);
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
	TestEqual(TEXT("Ten seconds initially"), Lobby->GetCountdownSecondsRemaining(), 10);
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

	AdvanceTimers(6.0f);
	Mode->Logout(Third->GetPlayerController());
	TestFalse(TEXT("Three to two cancels the countdown"), Lobby->IsCountingDown());
	TestTrue(TEXT("Remaining guest is still ready"), Lobby->AreAllPlayersReady());
	AdvanceTimers(4.2f);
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
	AdvanceTimers(9.5f);
	TestEqual(TEXT("No early travel"), TravelCount, 0);
	AdvanceTimers(0.6f);
	TestEqual(TEXT("Timer attempts one travel"), TravelCount, 1);
	TestFalse(TEXT("Travel refusal unlocks the lobby"), Lobby->IsCountingDown() || Mode->IsStartGameRequested());
	TestFalse(TEXT("Travel refusal clears team handoff"), Replacement->IsPendingLobbyTeamPreservation());
	bAcceptTravel = true;
	Mode->StartGame();
	AdvanceTimers(10.1f);
	TestEqual(TEXT("Successful retry travels exactly once"), TravelCount, 2);
	TestTrue(TEXT("Travel preserves both teams"), Host->IsPendingLobbyTeamPreservation() && Replacement->IsPendingLobbyTeamPreservation());
	TestFalse(TEXT("No second start during travel"), Mode->TryStartGame(HostController));
	return true;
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
	if (!TestNotNull(TEXT("PIE seamless travel is supported"), SeamlessPIE))
	{
		return false;
	}
	const int32 SavedSeamlessPIE = SeamlessPIE->GetInt();
	const bool bSavedFullFlow = GetDefault<UArenaDeveloperSettings>()->bTestFullGameFlowInPIE;
	SeamlessPIE->SetWithCurrentPriority(1);
	GetMutableDefault<UArenaDeveloperSettings>()->bTestFullGameFlowInPIE = true;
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
	Settings->SetClientWindowSize(FIntPoint(1280, 720));
	FRequestPlaySessionParams Request;
	Request.EditorPlaySettings = Settings;
	Request.bAllowOnlineSubsystem = false;
	GEditor->RequestPlaySession(Request);

	enum class EStage : uint8 { Join, Ready, Cancel, ReadyAgain, Countdown, Locked, Travel, Warmup };
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
		[this, Stage = EStage::Join, Deadline = FPlatformTime::Seconds() + 150.0, HostTeam = 0, GuestTeam = 0]() mutable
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
			if (Stage == EStage::Travel || Stage == EStage::Warmup)
			{
				const UArenaGamePhaseSubsystem* Phases = ServerWorld->GetSubsystem<UArenaGamePhaseSubsystem>();
				if (!Phases || !ServerWorld->GetMapName().EndsWith(TEXT("PVP_Resize_and_Design")))
				{
					return false;
				}
				if (Stage == EStage::Travel && Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Warmup"))))
				{
					AddInfo(TEXT("Server reached warmup on the match map."));
					Stage = EStage::Warmup;
				}
				if (!Phases->IsPhaseActive(FGameplayTag::RequestGameplayTag(TEXT("GamePhase.Playing")))
					|| !ClientWorld->GetMapName().EndsWith(TEXT("PVP_Resize_and_Design")))
				{
					return false;
				}
				TestTrue(TEXT("Warmup precedes gameplay"), Stage == EStage::Warmup);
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
				return true;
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
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([SavedDrivers, SeamlessPIE, SavedSeamlessPIE, bSavedFullFlow]()
	{
		GEngine->NetDriverDefinitions = SavedDrivers;
		SeamlessPIE->SetWithCurrentPriority(SavedSeamlessPIE);
		GetMutableDefault<UArenaDeveloperSettings>()->bTestFullGameFlowInPIE = bSavedFullFlow;
		return true;
	}));
	return true;
}

#endif // WITH_DEV_AUTOMATION_TESTS
