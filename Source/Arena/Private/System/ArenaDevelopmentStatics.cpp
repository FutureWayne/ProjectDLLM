// Copyright Ludens Studio. All Rights Reserved.

#include "System/ArenaDevelopmentStatics.h"

#include "Development/ArenaDeveloperSettings.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

#if !UE_BUILD_SHIPPING
UWorld* UArenaDevelopmentStatics::ResolveCommandWorld(UWorld* World)
{
	if (!GEngine || (World && World->WorldType != EWorldType::Editor))
	{
		return World;
	}

	// The editor console may pass the editor world. Never guess between multiple play instances.
	UWorld* PlayWorld = nullptr;
	for (const FWorldContext& Context : GEngine->GetWorldContexts())
	{
		if (Context.WorldType == EWorldType::PIE && IsValid(Context.World()))
		{
			if (PlayWorld)
			{
				return nullptr;
			}
			PlayWorld = Context.World();
		}
	}
	return PlayWorld;
}
#endif

bool UArenaDevelopmentStatics::ShouldSkipDirectlyToGameplay()
{
#if WITH_EDITOR
	if (GIsEditor)
	{
		return !GetDefault<UArenaDeveloperSettings>()->bTestFullGameFlowInPIE;
	}
#endif
	return false;
}
