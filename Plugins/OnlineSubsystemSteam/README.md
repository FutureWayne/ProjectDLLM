# Project Steam OSSv1 override

Upstream: Epic UE 5.8.3 OnlineSubsystemSteam (5.8.3-release). Source and descriptor copied without binaries or intermediates. The project plugin overrides the engine plugin of the same name.

Keep the following local changes when upgrading the plugin.

- Each search tracks its own expected lobby IDs. Cancelled tasks cannot clear a newer search. See `SteamLobbySearchState.h` and the original [search isolation patch](LOCAL_CHANGES.patch) against the whitespace-normalized upstream files.
- In `OnlineSessionInterfaceSteam.cpp`, set `bHosting` on creation and clear it on join. UE 5.9 initializes both named-session constructors to false. Steam can transfer ownership after the original host leaves, so ownership alone cannot identify the host.
- In `OnlineSessionAsyncLobbySteam.cpp`, both `FillMembersFromLobbyData` and `FOnlineAsyncTaskSteamUpdateLobby::Tick` call `ShouldSteamLobbyBeJoinable`. Only the original host can reopen a lobby when a seat becomes available. Closing the room disables joins before session cleanup.
- Map Steam `JoinLobby` responses `k_EChatRoomEnterResponseFull` and `k_EChatRoomEnterResponseDoesntExist` to `SessionIsFull` and `SessionDoesNotExist` so the frontend can explain the failure.

Run `Online.Steam.Session.HostFlagAndLobbyJoinability` in `SteamLobbySearchStateTests.cpp` to verify creator and guest flags, capacity changes, and closure. The test uses LAN sessions and requires no live Steam account.

Installed upstream build: UE 5.8.3, changelist 58210709.

Each task owns a thread-safe expected/received lobby set. Lobby update events accept only IDs expected by the active query; duplicates do not advance completion. Cancelled tasks retire without clearing another task's state. Steam supplies no query ID with a LobbyDataUpdate: a late update for an ID also expected by the retry may refresh that lobby, but unrelated lobby IDs cannot enter the retry.

Validation: ArenaEditor Win64 Development built with UE 5.8.3; CommonUser.Session (5 tests) and Online.Steam.Session.LateLobbyDataIsolation passed. Tests exercise query collection and session recovery without a live Steam connection; dual-account integration remains outstanding.

CommonUser cleanup has an independent 30-second watchdog. Expiry detaches its End/Destroy delegates, invalidates the cleanup generation, completes pending UI work, and requests frontend recovery once. The old OSS session interface remains quarantined and is polled to finish End/Destroy work. Its named session must actually disappear (a NoSession enum alone is insufficient) before multiplayer requests are accepted again. While quarantined, requests fail explicitly instead of leaving the UI Busy. A permanently stalled Steam backend may require restarting the game; removing the local session prematurely would allow old SDK tasks to affect a new GameSession.

CommonUser.Session.CleanupWatchdog uses an OSSv1 NULL-backend fixture for deterministic missing-callback, late-callback, generation, quarantine, and independent-deadline checks. It does not change the project's Steam configuration.

Full recovery-to-host integration is covered by `CommonUser.Integration.CleanupRecoveryHost`: it invokes public HostSession after watchdog expiry and actual backend retirement, then verifies real OSSv1 creation, map travel, a live IP listen server, exactly one success callback, and survival of late old cleanup callbacks. See [the isolated seven-test runner](../CommonUser/Tests/README.md). It exercises creation rather than a two-client join and does not replace Steam/SteamSockets integration testing. The real game-world fixture also exposed two missing parent lifecycle calls in ArenaAudioMixEffectsSubsystem; PostInitialize and OnWorldBeginPlay now call their base implementations.
