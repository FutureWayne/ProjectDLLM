// Copyright Ludens Studio. All Rights Reserved.

#include "UI/ArenaSessionBrowserLibrary.h"

#include "CommonSessionSubsystem.h"
#include "Misc/PackageName.h"

#define LOCTEXT_NAMESPACE "ArenaSessionBrowser"

namespace ArenaSessionBrowser
{
	struct FRoomMetadata
	{
		FString Title;
		FString Host;
		FString Mode;
		FString Map;
		bool bIsTdm = false;
		bool bIsPublic = false;
	};

	bool IsTdmMode(const FString& Mode)
	{
		return Mode.Equals(TEXT("TDM"), ESearchCase::IgnoreCase)
			|| Mode.Equals(TEXT("Team Deathmatch"), ESearchCase::IgnoreCase);
	}

	FRoomMetadata ReadMetadata(const UCommonSession_SearchResult& Room)
	{
		FRoomMetadata Data;
		bool bFound = false;
		Room.GetStringSetting(TEXT("GAMEMODE"), Data.Title, bFound);
		Room.GetStringSetting(TEXT("GAME_MODE"), Data.Mode, bFound);
		Room.GetStringSetting(TEXT("MAPNAME"), Data.Map, bFound);
		Data.Map = FPackageName::GetShortName(Data.Map);
		Data.Title.TrimStartAndEndInline();
		Data.Mode.TrimStartAndEndInline();

		Data.bIsPublic = Room.GetMaxPublicConnections() > 0;
#if COMMONUSER_OSSV1
		const FOnlineSession& Session = Room.Result.Session;
		Data.Host = Session.OwningUserName;
		Data.bIsPublic &= Session.SessionSettings.bShouldAdvertise && !UArenaSessionBrowserLibrary::IsFriendsOnlyRoom(&Room);
#endif
		if (Data.Title.IsEmpty())
		{
			Data.Title = Data.Host;
		}

		// Arena's original lobby advertises the host nickname in GAMEMODE and has only the TDM playlist.
		if (Data.Mode.IsEmpty() && (IsTdmMode(Data.Title) || Data.Map.Equals(TEXT("Lobby"), ESearchCase::IgnoreCase)))
		{
			Data.Mode = TEXT("TDM");
		}
		Data.bIsTdm = IsTdmMode(Data.Mode);
		return Data;
	}

	FText GetMapDisplayName(const FString& Map)
	{
		if (Map.IsEmpty())
		{
			return LOCTEXT("NoMap", "MAP UNAVAILABLE");
		}
		if (Map.Equals(TEXT("Lobby"), ESearchCase::IgnoreCase))
		{
			return LOCTEXT("LobbyMap", "Lobby");
		}
		if (Map.Equals(TEXT("PVP_Resize_and_Design"), ESearchCase::IgnoreCase))
		{
			return LOCTEXT("MatchMap", "Match Arena");
		}

		return FText::FromString(Map);
	}

	bool HasPing(int32 Ping)
	{
		return Ping >= 0 && Ping < 9999;
	}
}

bool UArenaSessionBrowserLibrary::CanJoinRoom(const UCommonSession_SearchResult* Room)
{
	return IsValid(Room) && Room->GetMaxPublicConnections() > 0 && Room->GetNumOpenPublicConnections() > 0;
}

bool UArenaSessionBrowserLibrary::IsFriendsOnlyRoom(const UCommonSession_SearchResult* Room)
{
#if COMMONUSER_OSSV1
	return IsValid(Room) && Room->Result.Session.SessionSettings.bAllowJoinViaPresenceFriendsOnly;
#else
	return false;
#endif
}

void UArenaSessionBrowserLibrary::FilterRooms(const UCommonSession_SearchSessionRequest* Request, const FText& Search,
	bool bHideFull, bool bPublicOnly, bool bLimitLatency, int32 ActiveTab, UObject* PreviousSelection,
	TArray<UObject*>& Rooms, int32& SelectedIndex, int32& AllCount, int32& TdmCount, int32& OpenCount)
{
	Rooms.Reset();
	SelectedIndex = INDEX_NONE;
	AllCount = 0;
	TdmCount = 0;
	OpenCount = 0;
	if (!IsValid(Request))
	{
		return;
	}

	const FString Query = Search.ToString().TrimStartAndEnd();
	const bool bSearchTdm = ArenaSessionBrowser::IsTdmMode(Query)
		|| Query.Equals(LOCTEXT("Tdm", "TDM").ToString(), ESearchCase::IgnoreCase);
	TArray<UCommonSession_SearchResult*> Matches;
	for (UCommonSession_SearchResult* Room : Request->Results)
	{
		if (!IsValid(Room))
		{
			continue;
		}

		const bool bCanJoin = CanJoinRoom(Room);
		const int32 Ping = Room->GetPingInMs();
		if ((bHideFull && !bCanJoin) || (bLimitLatency && (Ping < 0 || Ping >= 60)))
		{
			continue;
		}

		const ArenaSessionBrowser::FRoomMetadata Data = ArenaSessionBrowser::ReadMetadata(*Room);
		if (bPublicOnly && !Data.bIsPublic)
		{
			continue;
		}
		if (!Query.IsEmpty())
		{
			const bool bMatchesMode = Data.bIsTdm ? bSearchTdm : Data.Mode.Contains(Query, ESearchCase::IgnoreCase);
			if (!bMatchesMode && !Data.Title.Contains(Query, ESearchCase::IgnoreCase)
				&& !Data.Host.Contains(Query, ESearchCase::IgnoreCase) && !Data.Map.Contains(Query, ESearchCase::IgnoreCase)
				&& (Data.Map.IsEmpty() || !ArenaSessionBrowser::GetMapDisplayName(Data.Map).ToString().Contains(Query, ESearchCase::IgnoreCase)))
			{
				continue;
			}
		}

		++AllCount;
		TdmCount += Data.bIsTdm ? 1 : 0;
		OpenCount += bCanJoin ? 1 : 0;
		if ((ActiveTab == 1 && !Data.bIsTdm) || (ActiveTab == 2 && !bCanJoin))
		{
			continue;
		}
		Matches.Add(Room);
	}

	Matches.StableSort([](const UCommonSession_SearchResult& Left, const UCommonSession_SearchResult& Right)
	{
		const int32 LeftPing = Left.GetPingInMs();
		const int32 RightPing = Right.GetPingInMs();
		return (ArenaSessionBrowser::HasPing(LeftPing) ? LeftPing : MAX_int32)
			< (ArenaSessionBrowser::HasPing(RightPing) ? RightPing : MAX_int32);
	});
	Rooms.Append(Matches);
	if (!Rooms.IsEmpty())
	{
		SelectedIndex = FMath::Max(0, Rooms.IndexOfByKey(PreviousSelection));
	}
}

bool UArenaSessionBrowserLibrary::ReadRoomSettings(const UCommonSession_SearchResult* Room, FText& HostName,
	bool& bDedicated, bool& bLAN, bool& bAllowJoinInProgress, bool& bAllowInvites)
{
	HostName = FText::GetEmpty();
	bDedicated = false;
	bLAN = false;
	bAllowJoinInProgress = false;
	bAllowInvites = false;

#if COMMONUSER_OSSV1
	if (IsValid(Room))
	{
		const ArenaSessionBrowser::FRoomMetadata Data = ArenaSessionBrowser::ReadMetadata(*Room);
		// Legacy rooms advertise the owner's nickname as the session title.
		const FString Host = Data.Host.TrimStartAndEnd();
		if (!Host.Equals(Data.Title, ESearchCase::IgnoreCase))
		{
			HostName = FText::FromString(Host);
		}

		const FOnlineSessionSettings& Settings = Room->Result.Session.SessionSettings;
		bDedicated = Settings.bIsDedicated;
		bLAN = Settings.bIsLANMatch;
		bAllowJoinInProgress = Settings.bAllowJoinInProgress;
		bAllowInvites = Settings.bAllowInvites;
		return true;
	}
#endif
	return false;
}

void UArenaSessionBrowserLibrary::ReadRoom(const UCommonSession_SearchResult* Room, FText& Title, FText& Mode,
	FText& ArenaName, FText& Latency, int32& Players, int32& Capacity, int32& OpenSlots, int32& Ping, bool& bHighLatency)
{
	const bool bValid = IsValid(Room);
	const ArenaSessionBrowser::FRoomMetadata Data = bValid
		? ArenaSessionBrowser::ReadMetadata(*Room) : ArenaSessionBrowser::FRoomMetadata();
	Title = Data.Title.IsEmpty() ? LOCTEXT("NoTitle", "Unnamed session") : FText::FromString(Data.Title);
	Mode = Data.bIsTdm ? LOCTEXT("Tdm", "TDM") : FText::FromString(Data.Mode);
	ArenaName = ArenaSessionBrowser::GetMapDisplayName(Data.Map);
	Capacity = bValid ? FMath::Max(0, Room->GetMaxPublicConnections()) : 0;
	OpenSlots = bValid ? FMath::Clamp(Room->GetNumOpenPublicConnections(), 0, Capacity) : 0;
	Players = Capacity - OpenSlots;
	Ping = bValid ? Room->GetPingInMs() : -1;
	if (!ArenaSessionBrowser::HasPing(Ping))
	{
		Ping = -1;
	}
	Latency = Ping >= 0 ? FText::Format(LOCTEXT("Latency", "{0} ms"), FText::AsNumber(Ping)) : LOCTEXT("NoLatency", "—");
	bHighLatency = Ping > 120;
}

#undef LOCTEXT_NAMESPACE
