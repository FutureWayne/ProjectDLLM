// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

class FAutomationTestBase;
class UArenaConfirmationScreen;

namespace ArenaSettingsClientTests
{
	/** Exercise the first-run modal without writing to the player's save slot. */
	void ConfirmInitialLanguage(UArenaConfirmationScreen& Dialog, FAutomationTestBase& Test);
}

#endif
