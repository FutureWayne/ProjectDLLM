// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaSessionBrowserDebugCommands.h"

#include "ArenaLogChannels.h"
#include "CommonSessionSubsystem.h"
#include "CommonUIExtensions.h"
#include "Components/ListView.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameplayTagContainer.h"
#include "HAL/IConsoleManager.h"
#include "UI/ArenaActivatableWidget.h"
#include "UI/ArenaMenuNavButton.h"
#include "UObject/UObjectIterator.h"

#define LOCTEXT_NAMESPACE "ArenaSessionBrowserDebugCommands"

namespace ArenaSessionBrowserDebug
{
	const TCHAR* SessionBrowserClassPath = TEXT("/Game/UI/Menu/Menu/W_SessionBrowserScreen.W_SessionBrowserScreen_C");

	struct FMockRoomSpec
	{
		const TCHAR* Title = nullptr;
		const TCHAR* HostName = nullptr;
		const TCHAR* Mode = nullptr;
		const TCHAR* Map = nullptr;
		int32 MaxPlayers = 6;
		int32 OpenSlots = 3;
		int32 PingInMs = 24;
		bool bPublic = true;
		bool bAdvertise = true;
	};

	UWorld* ResolvePieWorld(UWorld* InWorld)
	{
		if (InWorld && InWorld->IsGameWorld())
		{
			return InWorld;
		}

		if (!GEngine)
		{
			return nullptr;
		}

		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* Candidate = Context.World();
			if (Candidate && (Context.WorldType == EWorldType::PIE || Context.WorldType == EWorldType::Game))
			{
				return Candidate;
			}
		}

		return nullptr;
	}

	bool IsSessionBrowserWidget(const UArenaActivatableWidget* Widget)
	{
		if (!IsValid(Widget) || Widget->HasAnyFlags(RF_ClassDefaultObject | RF_ArchetypeObject))
		{
			return false;
		}

		const UClass* WidgetClass = Widget->GetClass();
		return WidgetClass && WidgetClass->GetName().StartsWith(TEXT("W_SessionBrowserScreen"));
	}

	void AddMockRoom(UCommonSession_SearchSessionRequest* Request, const FMockRoomSpec& Spec)
	{
		if (!IsValid(Request))
		{
			return;
		}

		UCommonSession_SearchResult* Room = NewObject<UCommonSession_SearchResult>(Request);
#if COMMONUSER_OSSV1
		FOnlineSession& Session = Room->Result.Session;
		if (Spec.HostName && Spec.HostName[0] != TEXT('\0'))
		{
			Session.OwningUserName = Spec.HostName;
		}
		else if (Spec.Title && Spec.Title[0] != TEXT('\0'))
		{
			Session.OwningUserName = FString::Printf(TEXT("Runner-%02d"), Request->Results.Num() + 1);
		}
		else
		{
			Session.OwningUserName = TEXT("Operator-09");
		}

		Session.SessionSettings.NumPublicConnections = FMath::Max(0, Spec.MaxPlayers);
		Session.NumOpenPublicConnections = FMath::Clamp(Spec.OpenSlots, 0, Session.SessionSettings.NumPublicConnections);
		Session.SessionSettings.bShouldAdvertise = Spec.bAdvertise;
		Session.SessionSettings.bAllowJoinViaPresenceFriendsOnly = !Spec.bPublic;

		if (Spec.Title)
		{
			Session.SessionSettings.Set(FName(TEXT("GAMEMODE")), FString(Spec.Title), EOnlineDataAdvertisementType::ViaOnlineService);
		}
		if (Spec.Mode)
		{
			Session.SessionSettings.Set(FName(TEXT("GAME_MODE")), FString(Spec.Mode), EOnlineDataAdvertisementType::ViaOnlineService);
		}
		if (Spec.Map)
		{
			Session.SessionSettings.Set(FName(TEXT("MAPNAME")), FString(Spec.Map), EOnlineDataAdvertisementType::ViaOnlineService);
		}

		Room->Result.PingInMs = Spec.PingInMs;
#endif
		Request->Results.Add(Room);
	}

	void PopulateMixedRooms(UCommonSession_SearchSessionRequest* Request)
	{
		const FMockRoomSpec Specs[] =
		{
			// Low-ping public open TDM rooms
			{ TEXT("VECTOR PRIME"), TEXT("Nova"), TEXT("TDM"), TEXT("/Game/Maps/The Grid"), 6, 3, 18, true, true },
			{ TEXT("NEON CITADEL"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/Nexus"), 6, 5, 26, true, true },
			// Long room name overflow check
			{ TEXT("HYPERION TACTICAL ARENA SECTOR 09 OVERDRIVE"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/The Grid"), 6, 2, 29, true, true },
			// Legacy Lobby session (missing GAME_MODE inferred as TDM) & almost full (5/6)
			{ TEXT("NIGHT SHIFT"), nullptr, nullptr, TEXT("/Game/Maps/Lobby"), 6, 1, 34, true, true },
			// Full public room (6/6, inspectable but not joinable)
			{ TEXT("CIRCUIT BREAKERS"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/The Grid"), 6, 0, 38, true, true },
			// Non-TDM public room (FFA)
			{ TEXT("ZERO GRAVITY"), nullptr, TEXT("FFA"), TEXT("/Game/Maps/Nexus"), 6, 4, 41, true, true },
			// Friends-only room with long mode display name
			{ TEXT("AFTERGLOW"), nullptr, TEXT("Team Deathmatch"), TEXT("/Game/Maps/Helix"), 6, 4, 44, false, true },
			// Missing metadata fallback (empty title -> OwningUserName, missing map -> MAP UNAVAILABLE)
			{ nullptr, TEXT("Operator-09"), nullptr, nullptr, 6, 5, 52, true, true },
			// Exact 60 ms boundary (excluded by PING < 60 MS filter)
			{ TEXT("OVERDRIVE"), nullptr, TEXT("FFA"), TEXT("/Game/Maps/Sector 07"), 6, 3, 60, true, true },
			// Medium latency room
			{ TEXT("ECHO CHAMBER"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/Nexus"), 6, 2, 88, true, true },
			// High latency room (>120 ms warning state)
			{ TEXT("SOLAR FLARE"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/PVP_Resize_and_Design"), 6, 4, 168, true, true },
			// Unknown latency room (9999 -> em dash, sorted last)
			{ TEXT("FINAL LAP"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/Helix"), 6, 4, 9999, false, true },
		};

		for (const FMockRoomSpec& Spec : Specs)
		{
			AddMockRoom(Request, Spec);
		}
	}

	void PopulateFullRooms(UCommonSession_SearchSessionRequest* Request)
	{
		const FMockRoomSpec Specs[] =
		{
			{ TEXT("CIRCUIT BREAKERS"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/The Grid"), 6, 0, 21, true, true },
			{ TEXT("APEX LOCKDOWN"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/Nexus"), 6, 0, 48, true, true },
			{ TEXT("IRON VAULT"), nullptr, TEXT("FFA"), TEXT("/Game/Maps/Helix"), 8, 0, 84, false, true },
			{ TEXT("REDLINE SQUAD"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/Sector 07"), 4, 0, 152, true, true },
		};

		for (const FMockRoomSpec& Spec : Specs)
		{
			AddMockRoom(Request, Spec);
		}
	}

	void PopulateLatencyRooms(UCommonSession_SearchSessionRequest* Request)
	{
		const FMockRoomSpec Specs[] =
		{
			{ TEXT("PING 12MS OPTIMAL"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/The Grid"), 6, 4, 12, true, true },
			{ TEXT("PING 35MS GOOD"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/Nexus"), 6, 3, 35, true, true },
			{ TEXT("PING 59MS CUTOFF IN"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/Helix"), 6, 2, 59, true, true },
			{ TEXT("PING 60MS CUTOFF OUT"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/Sector 07"), 6, 3, 60, true, true },
			{ TEXT("PING 95MS MEDIUM"), nullptr, TEXT("FFA"), TEXT("/Game/Maps/Nexus"), 6, 4, 95, true, true },
			{ TEXT("PING 135MS HIGH"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/The Grid"), 6, 2, 135, true, true },
			{ TEXT("PING 240MS CRITICAL"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/Helix"), 6, 1, 240, true, true },
			{ TEXT("PING UNKNOWN"), nullptr, TEXT("TDM"), TEXT("/Game/Maps/Lobby"), 6, 5, 9999, true, true },
		};

		for (const FMockRoomSpec& Spec : Specs)
		{
			AddMockRoom(Request, Spec);
		}
	}

	void PopulateScrollRooms(UCommonSession_SearchSessionRequest* Request, int32 Count)
	{
		const int32 ClampedCount = FMath::Clamp(Count, 1, 100);
		const TCHAR* Maps[] =
		{
			TEXT("/Game/Maps/The Grid"),
			TEXT("/Game/Maps/Nexus"),
			TEXT("/Game/Maps/Helix"),
			TEXT("/Game/Maps/Sector 07"),
			TEXT("/Game/Maps/Lobby"),
		};
		const int32 Pings[] = { 16, 28, 42, 58, 74, 112, 165, 9999 };

		for (int32 Index = 0; Index < ClampedCount; ++Index)
		{
			const FString RoomTitle = FString::Printf(TEXT("GRID SECTOR %02d"), Index + 1);
			const FString HostName = FString::Printf(TEXT("Host-%02d"), Index + 1);
			const bool bIsFull = (Index % 5) == 4;
			const bool bIsPublic = (Index % 4) != 3;
			const TCHAR* Mode = (Index % 3 == 2) ? TEXT("FFA") : TEXT("TDM");
			const int32 OpenSlots = bIsFull ? 0 : ((Index % 5) + 1);

			FMockRoomSpec Spec;
			Spec.Title = *RoomTitle;
			Spec.HostName = *HostName;
			Spec.Mode = Mode;
			Spec.Map = Maps[Index % UE_ARRAY_COUNT(Maps)];
			Spec.MaxPlayers = 6;
			Spec.OpenSlots = OpenSlots;
			Spec.PingInMs = Pings[Index % UE_ARRAY_COUNT(Pings)];
			Spec.bPublic = bIsPublic;
			Spec.bAdvertise = true;
			AddMockRoom(Request, Spec);
		}
	}

	void UnbindPreviousSearchRequest(UArenaActivatableWidget* BrowserWidget)
	{
		if (!IsValid(BrowserWidget))
		{
			return;
		}

		FObjectProperty* SearchProperty = FindFProperty<FObjectProperty>(BrowserWidget->GetClass(), TEXT("SearchRequest"));
		if (!SearchProperty)
		{
			return;
		}

		UCommonSession_SearchSessionRequest* PreviousRequest = Cast<UCommonSession_SearchSessionRequest>(
			SearchProperty->GetObjectPropertyValue_InContainer(BrowserWidget));
		if (IsValid(PreviousRequest))
		{
			if (const FMulticastDelegateProperty* K2DelegateProperty = FindFProperty<FMulticastDelegateProperty>(
				UCommonSession_SearchSessionRequest::StaticClass(), TEXT("K2_OnSearchFinished")))
			{
				K2DelegateProperty->ClearDelegate(PreviousRequest);
			}
			PreviousRequest->OnSearchFinished.Clear();
		}
	}

	void InvokeBlueprintEvent(UObject* Target, FName EventName)
	{
		if (!IsValid(Target))
		{
			return;
		}

		if (UFunction* EventFunction = Target->FindFunction(EventName))
		{
			Target->ProcessEvent(EventFunction, nullptr);
		}
	}

	void ApplySearchingState(UArenaActivatableWidget* BrowserWidget)
	{
		UnbindPreviousSearchRequest(BrowserWidget);

		if (FBoolProperty* RefreshingProperty = FindFProperty<FBoolProperty>(BrowserWidget->GetClass(), TEXT("bRefreshing")))
		{
			RefreshingProperty->SetPropertyValue_InContainer(BrowserWidget, true);
		}

		if (UArenaMenuNavButton* RefreshButton = Cast<UArenaMenuNavButton>(BrowserWidget->GetWidgetFromName(TEXT("RefreshListAction"))))
		{
			RefreshButton->SetBusy(true, LOCTEXT("MockRefreshing", "REFRESHING"));
		}

		if (UWidget* QuickJoin = BrowserWidget->GetWidgetFromName(TEXT("QuickJoinAction")))
		{
			QuickJoin->SetIsEnabled(false);
		}

		if (UWidget* HostRoom = BrowserWidget->GetWidgetFromName(TEXT("HostRoomAction")))
		{
			HostRoom->SetIsEnabled(false);
		}

		if (UArenaButtonBase* AllTab = Cast<UArenaButtonBase>(BrowserWidget->GetWidgetFromName(TEXT("AllTab"))))
		{
			AllTab->SetButtonText(LOCTEXT("AllZero", "ALL (0)"));
		}

		if (UArenaButtonBase* TdmTab = Cast<UArenaButtonBase>(BrowserWidget->GetWidgetFromName(TEXT("TdmTab"))))
		{
			TdmTab->SetButtonText(LOCTEXT("TdmZero", "TDM (0)"));
		}

		if (UArenaButtonBase* OpenTab = Cast<UArenaButtonBase>(BrowserWidget->GetWidgetFromName(TEXT("OpenTab"))))
		{
			OpenTab->SetButtonText(LOCTEXT("OpenZero", "OPEN SLOTS (0)"));
		}

		if (UListView* ListView = Cast<UListView>(BrowserWidget->GetWidgetFromName(TEXT("ListView"))))
		{
			ListView->ClearSelection();
			ListView->ClearListItems();
		}

		if (UWidget* NoGamesBorder = BrowserWidget->GetWidgetFromName(TEXT("NoGamesBorder")))
		{
			NoGamesBorder->SetVisibility(ESlateVisibility::Collapsed);
		}

		if (UWidget* ListRefreshLoader = BrowserWidget->GetWidgetFromName(TEXT("ListRefreshLoader")))
		{
			InvokeBlueprintEvent(ListRefreshLoader, TEXT("ApplyAppearance"));
		}

		if (UWidget* ListRefreshStateBox = BrowserWidget->GetWidgetFromName(TEXT("ListRefreshStateBox")))
		{
			ListRefreshStateBox->SetVisibility(ESlateVisibility::HitTestInvisible);
		}

		InvokeBlueprintEvent(BrowserWidget, TEXT("UpdateRoomBriefing"));
	}

	void LogUsage()
	{
		UE_LOG(LogArena, Display,
			TEXT("Usage: Arena.UI.SessionBrowser.Mock [Preset] [Count]\n")
			TEXT("  mixed (default) - 12 rooms covering open/full, TDM/FFA/legacy Lobby, public/friends-only, low/60ms/medium/high/unknown ping, missing metadata, long name\n")
			TEXT("  empty / clear   - 0 rooms (empty state, cleared briefing, disabled join)\n")
			TEXT("  full            - 4 full rooms (unjoinable briefing, HIDE FULL filter test)\n")
			TEXT("  latency         - 8 rooms spanning 12ms..240ms + unknown ping (sorting & PING < 60 MS cutoff)\n")
			TEXT("  scroll [Count]  - scrollable list (default 24, max 100) cycling mixed states\n")
			TEXT("  searching / busy - active refresh lock state (Refresh busy spinner, disabled Quick Join / Host Room)"));
	}

	void ExecuteMockCommand(const TArray<FString>& Args, UWorld* InWorld)
	{
		const FString Preset = Args.IsValidIndex(0) ? Args[0].ToLower() : TEXT("mixed");
		if (Preset == TEXT("help") || Preset == TEXT("?"))
		{
			LogUsage();
			return;
		}

		int32 ScrollCount = 24;
		if (Args.IsValidIndex(1))
		{
			ScrollCount = FCString::Atoi(*Args[1]);
			if (ScrollCount <= 0)
			{
				ScrollCount = 24;
			}
		}

		UWorld* TargetWorld = ResolvePieWorld(InWorld);
		if (!TargetWorld)
		{
			UE_LOG(LogArena, Warning, TEXT("Arena.UI.SessionBrowser.Mock requires an active PIE or game world."));
			return;
		}

		UArenaActivatableWidget* BrowserWidget = FArenaSessionBrowserDebugCommands::FindOrOpenSessionBrowser(TargetWorld);
		if (!BrowserWidget)
		{
			UE_LOG(LogArena, Warning, TEXT("Arena.UI.SessionBrowser.Mock could not find or open W_SessionBrowserScreen in %s."),
				*GetNameSafe(TargetWorld));
			return;
		}

		if (FArenaSessionBrowserDebugCommands::ApplyPreset(BrowserWidget, Preset, ScrollCount))
		{
			UE_LOG(LogArena, Display, TEXT("Arena.UI.SessionBrowser.Mock applied preset '%s' to %s."),
				*Preset, *GetNameSafe(BrowserWidget));
		}
		else
		{
			UE_LOG(LogArena, Warning, TEXT("Arena.UI.SessionBrowser.Mock unknown preset '%s'."), *Preset);
			LogUsage();
		}
	}

	FAutoConsoleCommandWithWorldAndArgs GSessionBrowserMockCommand(
		TEXT("Arena.UI.SessionBrowser.Mock"),
		TEXT("Populate W_SessionBrowserScreen in PIE with mock rooms. Usage: Arena.UI.SessionBrowser.Mock [mixed|empty|full|latency|scroll [Count]|searching|help]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ExecuteMockCommand),
		ECVF_Default);
}

UArenaActivatableWidget* FArenaSessionBrowserDebugCommands::FindOrOpenSessionBrowser(UWorld* World)
{
	if (!IsValid(World) || !World->IsGameWorld())
	{
		return nullptr;
	}

	UArenaActivatableWidget* FallbackWidget = nullptr;
	for (TObjectIterator<UArenaActivatableWidget> It; It; ++It)
	{
		UArenaActivatableWidget* Candidate = *It;
		if (!ArenaSessionBrowserDebug::IsSessionBrowserWidget(Candidate) || Candidate->GetWorld() != World)
		{
			continue;
		}

		if (Candidate->IsActivated())
		{
			return Candidate;
		}

		if (!FallbackWidget)
		{
			FallbackWidget = Candidate;
		}
	}

	if (FallbackWidget)
	{
		return FallbackWidget;
	}

	UGameInstance* GameInstance = World->GetGameInstance();
	ULocalPlayer* LocalPlayer = GameInstance ? GameInstance->GetFirstGamePlayer() : nullptr;
	if (!LocalPlayer)
	{
		return nullptr;
	}

	UClass* BrowserClass = LoadClass<UCommonActivatableWidget>(nullptr, ArenaSessionBrowserDebug::SessionBrowserClassPath);
	if (!BrowserClass)
	{
		UE_LOG(LogArena, Error, TEXT("Failed to load %s."), ArenaSessionBrowserDebug::SessionBrowserClassPath);
		return nullptr;
	}

	const FGameplayTag MenuLayerTag = FGameplayTag::RequestGameplayTag(FName(TEXT("UI.Layer.Menu")), false);
	if (!MenuLayerTag.IsValid())
	{
		UE_LOG(LogArena, Error, TEXT("Failed to resolve gameplay tag UI.Layer.Menu."));
		return nullptr;
	}

	UCommonActivatableWidget* PushedWidget = UCommonUIExtensions::PushContentToLayer_ForPlayer(
		LocalPlayer, MenuLayerTag, BrowserClass);
	return Cast<UArenaActivatableWidget>(PushedWidget);
}

bool FArenaSessionBrowserDebugCommands::ApplyPreset(UArenaActivatableWidget* BrowserWidget, const FString& PresetName, int32 ScrollCount)
{
	if (!IsValid(BrowserWidget))
	{
		return false;
	}

	const FString NormalizedPreset = PresetName.IsEmpty() ? TEXT("mixed") : PresetName.ToLower();
	if (NormalizedPreset == TEXT("searching") || NormalizedPreset == TEXT("busy"))
	{
		ArenaSessionBrowserDebug::ApplySearchingState(BrowserWidget);
		return true;
	}

	FObjectProperty* SearchProperty = FindFProperty<FObjectProperty>(BrowserWidget->GetClass(), TEXT("SearchRequest"));
	if (!SearchProperty)
	{
		UE_LOG(LogArena, Warning, TEXT("ApplyPreset failed: SearchRequest property not found on %s."), *GetNameSafe(BrowserWidget));
		return false;
	}

	UCommonSession_SearchSessionRequest* Request = NewObject<UCommonSession_SearchSessionRequest>(BrowserWidget);
	if (NormalizedPreset == TEXT("mixed") || NormalizedPreset == TEXT("all"))
	{
		ArenaSessionBrowserDebug::PopulateMixedRooms(Request);
	}
	else if (NormalizedPreset == TEXT("empty") || NormalizedPreset == TEXT("clear"))
	{
		// Keep Results empty.
	}
	else if (NormalizedPreset == TEXT("full"))
	{
		ArenaSessionBrowserDebug::PopulateFullRooms(Request);
	}
	else if (NormalizedPreset == TEXT("latency"))
	{
		ArenaSessionBrowserDebug::PopulateLatencyRooms(Request);
	}
	else if (NormalizedPreset == TEXT("scroll"))
	{
		ArenaSessionBrowserDebug::PopulateScrollRooms(Request, ScrollCount);
	}
	else
	{
		return false;
	}

	ArenaSessionBrowserDebug::UnbindPreviousSearchRequest(BrowserWidget);
	SearchProperty->SetObjectPropertyValue_InContainer(BrowserWidget, Request);

	ArenaSessionBrowserDebug::InvokeBlueprintEvent(BrowserWidget, TEXT("UnlockAfterSearchFinish"));
	ArenaSessionBrowserDebug::InvokeBlueprintEvent(BrowserWidget, TEXT("FilterSessions"));
	return true;
}

#undef LOCTEXT_NAMESPACE
