// Copyright Epic Games, Inc. All Rights Reserved.
#include "SteamLobbySearchState.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "OnlineSessionAsyncLobbySteam.h"
#include "OnlineSessionInterfaceSteam.h"
#include "OnlineSubsystemSteam.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSteamLateLobbyDataTest, "Online.Steam.Session.LateLobbyDataIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSteamLateLobbyDataTest::RunTest(const FString& Parameters)
{
	FSteamLobbySearchState OldQuery;
	OldQuery.SetExpected(TSet<uint64>{101, 102});
	OldQuery.Accept(101);
	OldQuery.Cancel();
	FSteamLobbySearchState Retry;
	// Updates arriving before the replacement has its own result list are ignored.
	TestFalse(TEXT("Old lobby data cannot enter an uninitialized retry"), Retry.Accept(102));
	Retry.SetExpected(TSet<uint64>{201, 202});
	TestFalse(TEXT("Late old LobbyDataUpdate is rejected by retry"), Retry.Accept(102));
	TestFalse(TEXT("Cancelled task cannot accept more lobby data"), OldQuery.Accept(102));
	TestTrue(TEXT("Cancelled result snapshot is empty"), OldQuery.GetReceived().IsEmpty());
	TestTrue(TEXT("Retry accepts its first expected lobby"), Retry.Accept(201));
	Retry.Accept(201);
	TestFalse(TEXT("Duplicate updates cannot complete retry early"), Retry.HasAll());
	TestEqual(TEXT("Only the expected unique lobby is collected"), Retry.GetReceived().Num(), 1);
	Retry.Accept(202);
	TestTrue(TEXT("Retry completes only when its own lobby set arrives"), Retry.HasAll());
	TestEqual(TEXT("Retry results exclude old lobbies"), Retry.GetReceived().Num(), 2);
	TestFalse(TEXT("Stale lobby cannot alter completed retry results"), Retry.Accept(101));
	TestEqual(TEXT("Old query remains cancelled after retry completes"), OldQuery.GetReceived().Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSteamHostFlagAndLobbyJoinabilityTest, "Online.Steam.Session.HostFlagAndLobbyJoinability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSteamHostFlagAndLobbyJoinabilityTest::RunTest(const FString& Parameters)
{
	FOnlineSubsystemSteam SteamSubsystem(FName(TEXT("SteamHostFlagTest")));
	FOnlineSessionSteam SessionInterface(&SteamSubsystem);
	ON_SCOPE_EXIT
	{
		SessionInterface.RemoveNamedSession(NAME_GameSession);
	};

	FOnlineSessionSettings HostSettings;
	HostSettings.bIsLANMatch = true;
	HostSettings.bShouldAdvertise = false;
	HostSettings.bAllowJoinInProgress = true;
	HostSettings.NumPublicConnections = 6;

	TestTrue(TEXT("CreateSession succeeds for host session"), SessionInterface.CreateSession(0, NAME_GameSession, HostSettings));
	FNamedOnlineSession* CreatedSession = SessionInterface.GetNamedSession(NAME_GameSession);
	if (!TestNotNull(TEXT("Created Steam named session exists"), CreatedSession))
	{
		return false;
	}

	TestTrue(TEXT("Creator session sets bHosting=true immediately on creation"), CreatedSession->bHosting);
	TestTrue(TEXT("Normal open host lobby stays joinable (1/6)"), ShouldSteamLobbyBeJoinable(*CreatedSession, 1, 6));
	TestTrue(TEXT("Host lobby with vacancy after departure stays joinable (5/6)"), ShouldSteamLobbyBeJoinable(*CreatedSession, 5, 6));
	TestFalse(TEXT("Full host lobby is marked unjoinable (6/6)"), ShouldSteamLobbyBeJoinable(*CreatedSession, 6, 6));
	TestFalse(TEXT("Zero-capacity host lobby is marked unjoinable"), ShouldSteamLobbyBeJoinable(*CreatedSession, 0, 0));

	// Simulate active host room closure (UpdateSession disables join-in-progress before destroy).
	CreatedSession->SessionSettings.bAllowJoinInProgress = false;
	TestFalse(TEXT("Host lobby actively closing with bAllowJoinInProgress=false is unjoinable"), ShouldSteamLobbyBeJoinable(*CreatedSession, 2, 6));
	CreatedSession->SessionSettings.bAllowJoinInProgress = true;

	FOnlineSessionSearchResult SearchResult;
	SearchResult.Session = *CreatedSession;
	SearchResult.Session.SessionSettings.bAllowJoinInProgress = true;
	SessionInterface.RemoveNamedSession(NAME_GameSession);

	TestTrue(TEXT("JoinSession succeeds for guest session"), SessionInterface.JoinSession(0, NAME_GameSession, SearchResult));
	FNamedOnlineSession* JoinedSession = SessionInterface.GetNamedSession(NAME_GameSession);
	if (!TestNotNull(TEXT("Joined Steam named session exists"), JoinedSession))
	{
		return false;
	}

	TestFalse(TEXT("Joiner session keeps bHosting=false"), JoinedSession->bHosting);
	TestFalse(TEXT("Non-host guest cannot mark lobby joinable with vacancy (1/6)"), ShouldSteamLobbyBeJoinable(*JoinedSession, 1, 6));
	TestFalse(TEXT("Migrated non-host guest cannot reopen lobby joinability (5/6)"), ShouldSteamLobbyBeJoinable(*JoinedSession, 5, 6));
	return true;
}
#endif
