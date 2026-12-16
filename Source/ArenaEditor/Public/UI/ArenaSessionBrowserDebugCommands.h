// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UArenaActivatableWidget;
class UWorld;

/**
 * PIE debug helpers and console commands for populating W_SessionBrowserScreen
 * with synthetic rooms covering all UI states without an online backend.
 */
struct ARENAEDITOR_API FArenaSessionBrowserDebugCommands
{
	/**
	 * Populates an existing W_SessionBrowserScreen instance with the requested preset.
	 * Supported presets: mixed (default), all, empty, clear, full, latency, scroll, searching, busy.
	 */
	static bool ApplyPreset(UArenaActivatableWidget* BrowserWidget, const FString& PresetName, int32 ScrollCount = 24);

	/** Finds an active W_SessionBrowserScreen in the PIE world or pushes one onto UI.Layer.Menu. */
	static UArenaActivatableWidget* FindOrOpenSessionBrowser(UWorld* World);
};
