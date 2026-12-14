// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "ArenaSessionBrowserLibrary.generated.h"

class UCommonSession_SearchResult;
class UCommonSession_SearchSessionRequest;

/** Shared interpretation of advertised session metadata for the browser and recycled entries. */
UCLASS()
class ARENA_API UArenaSessionBrowserLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	/** Produce a ListView source and the counts before applying the active tab. */
	UFUNCTION(BlueprintCallable, Category = "Arena|Sessions")
	static void FilterRooms(const UCommonSession_SearchSessionRequest* Request, const FText& Search, bool bHideFull,
		bool bPublicOnly, bool bLimitLatency, int32 ActiveTab, UObject* PreviousSelection,
		TArray<UObject*>& Rooms, int32& SelectedIndex, int32& AllCount, int32& TdmCount, int32& OpenCount);

	UFUNCTION(BlueprintCallable, Category = "Arena|Sessions")
	static void ReadRoom(const UCommonSession_SearchResult* Room, FText& Title, FText& Mode, FText& ArenaName,
		FText& Latency, int32& Players, int32& Capacity, int32& OpenSlots, int32& Ping, bool& bHighLatency);

	UFUNCTION(BlueprintPure, Category = "Arena|Sessions")
	static bool CanJoinRoom(const UCommonSession_SearchResult* Room);
};
