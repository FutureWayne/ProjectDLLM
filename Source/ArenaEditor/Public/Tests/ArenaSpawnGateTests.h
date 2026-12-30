// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#if WITH_DEV_AUTOMATION_TESTS

#include "CoreTypes.h"

class AArenaCharacter;
class FAutomationTestBase;

namespace ArenaLobbyFlow
{
	/** Verify all six exit barriers and a pawn's team-specific passage on this peer. */
	void CheckGates(FAutomationTestBase& Test, AArenaCharacter* Character, int32 TeamId, bool bOpen);
}

#endif // WITH_DEV_AUTOMATION_TESTS
