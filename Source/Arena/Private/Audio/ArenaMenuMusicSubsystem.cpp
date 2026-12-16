// Copyright Ludens Studio. All Rights Reserved.

#include "Audio/ArenaMenuMusicSubsystem.h"

#include "ArenaLogChannels.h"
#include "Audio/ArenaAudioSettings.h"
#include "Audio/ArenaMenuMusicSet.h"
#include "Components/AudioComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Sound/SoundBase.h"

void UArenaMenuMusicSubsystem::OnWorldBeginPlay(UWorld& World)
{
	if (!FApp::CanEverRenderAudio() || World.IsNetMode(NM_DedicatedServer) || !World.AllowAudioPlayback())
	{
		return;
	}

	const TSoftObjectPtr<UArenaMenuMusicSet>& MusicSet = GetDefault<UArenaAudioSettings>()->MenuMusic;
	const UArenaMenuMusicSet* Settings = MusicSet.LoadSynchronous();
	if (!Settings)
	{
		if (!MusicSet.IsNull())
		{
			UE_LOG(LogArena, Warning, TEXT("Failed to load menu music set %s"), *MusicSet.ToString());
		}
		SetMenuMusic(nullptr, 0.0f);
		return;
	}

	const TSoftObjectPtr<UWorld> Map(FSoftObjectPath(UWorld::RemovePIEPrefix(World.GetPathName())));
	const TSoftObjectPtr<USoundBase> Track = Settings->Tracks.FindRef(Map);
	USoundBase* Sound = Track.LoadSynchronous();
	if (!Sound && !Track.IsNull())
	{
		UE_LOG(LogArena, Warning, TEXT("Failed to load menu music %s for %s"), *Track.ToString(), *Map.ToString());
	}

	SetMenuMusic(Sound, Settings->CrossfadeSeconds);
}

void UArenaMenuMusicSubsystem::SetMenuMusic(USoundBase* Track, float FadeSeconds)
{
	const USoundBase* PlayingTrack = IsValid(CurrentMusic) && CurrentMusic->IsPlaying() ? CurrentMusic->GetSound() : nullptr;
	if (PlayingTrack == Track)
	{
		return;
	}

	// Keep at most one outgoing voice even if another travel interrupts the crossfade.
	if (IsValid(FadingMusic))
	{
		FadingMusic->Stop();
	}
	FadingMusic = nullptr;

	FadeSeconds = FMath::Max(0.0f, FadeSeconds);
	if (PlayingTrack)
	{
		FadingMusic = CurrentMusic;
		FadingMusic->FadeOut(FadeSeconds, 0.0f);
	}
	CurrentMusic = nullptr;

	if (!Track)
	{
		return;
	}

	// A device-owned 2D component survives level unload until the next stage takes over.
	CurrentMusic = UGameplayStatics::CreateSound2D(GetGameInstance(), Track, 1.0f, 1.0f, 0.0f, nullptr,
		/*bPersistAcrossLevelTransition=*/true, /*bAutoDestroy=*/true);
	if (CurrentMusic)
	{
		CurrentMusic->FadeIn(FadeSeconds);
	}
}

void UArenaMenuMusicSubsystem::Deinitialize()
{
	if (IsValid(CurrentMusic))
	{
		CurrentMusic->Stop();
	}
	if (IsValid(FadingMusic))
	{
		FadingMusic->Stop();
	}
	CurrentMusic = nullptr;
	FadingMusic = nullptr;

	Super::Deinitialize();
}
