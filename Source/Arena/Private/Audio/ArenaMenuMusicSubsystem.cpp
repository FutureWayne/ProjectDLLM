// Copyright Ludens Studio. All Rights Reserved.

#include "Audio/ArenaMenuMusicSubsystem.h"

#include "ArenaLogChannels.h"
#include "Async/Async.h"
#include "Audio/ArenaAudioSettings.h"
#include "Audio/ArenaLobbyMusicWave.h"
#include "Audio/ArenaMenuMusicSet.h"
#include "Components/AudioComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "GameState/ArenaLobbyGameState.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundClass.h"

void UArenaMenuMusicSubsystem::OnWorldBeginPlay(UWorld& World)
{
	if (!FApp::CanEverRenderAudio() || World.IsNetMode(NM_DedicatedServer) || !World.AllowAudioPlayback())
	{
		return;
	}

	const UArenaAudioSettings* AudioSettings = GetDefault<UArenaAudioSettings>();
	const TSoftObjectPtr<UArenaMenuMusicSet>& MusicSet = AudioSettings->MenuMusic;
	const UArenaMenuMusicSet* Settings = MusicSet.LoadSynchronous();
	const TSoftObjectPtr<UWorld> Map(FSoftObjectPath(UWorld::RemovePIEPrefix(World.GetPathName())));
	if (Map == AudioSettings->LobbyMusicMap)
	{
		if (LobbyWorld.Get() != &World)
		{
			SetMenuMusic(nullptr, Settings ? Settings->CrossfadeSeconds : 0.0f);
			StartLobbyMusic(World);
		}
		return;
	}

	if (!Settings)
	{
		if (!MusicSet.IsNull())
		{
			UE_LOG(LogArena, Warning, TEXT("Failed to load menu music set %s"), *MusicSet.ToString());
		}
		SetMenuMusic(nullptr, 0.0f);
		return;
	}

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
	StopLobbyMusic();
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

void UArenaMenuMusicSubsystem::StartLobbyMusic(UWorld& World)
{
	USoundClass* MusicClass = GetDefault<UArenaAudioSettings>()->LobbyMusicClass.LoadSynchronous();
	if (!MusicClass)
	{
		UE_LOG(LogArena, Warning, TEXT("Lobby music requires a valid music sound class"));
		return;
	}

	const TSharedRef<FArenaLobbyMusicGenerator> Generator = MakeShared<FArenaLobbyMusicGenerator>();
	UArenaLobbyMusicWave* Wave = NewObject<UArenaLobbyMusicWave>(this);
	Wave->Initialize(MusicClass, Generator);
	CurrentMusic = UGameplayStatics::CreateSound2D(&World, Wave);
	if (!CurrentMusic)
	{
		return;
	}

	LobbyWorld = &World;
	LobbyGenerator = Generator;
	World.GameStateSetEvent.AddUObject(this, &ThisClass::HandleGameStateSet);
	FWorldDelegates::OnWorldBeginTearDown.AddUObject(this, &ThisClass::HandleWorldTearDown);
	HandleGameStateSet(World.GetGameState());
	if (LobbyGenerator)
	{
		LoadLobbyTracks();
		// Pause the entire mix and its clock together. This component never persists through travel.
		CurrentMusic->bIsUISound = false;
		CurrentMusic->Play();
	}
}

void UArenaMenuMusicSubsystem::LoadLobbyTracks()
{
	const FString Manifest = FPaths::ProjectContentDir() / GetDefault<UArenaAudioSettings>()->LobbyMusicManifest;
	const TWeakObjectPtr<ThisClass> Owner(this);
	AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, [Generator = LobbyGenerator, Manifest, Owner]()
	{
		if (!Generator->LoadTracks(Manifest))
		{
			AsyncTask(ENamedThreads::GameThread, [Owner, Generator]()
			{
				if (Owner.IsValid() && Owner->LobbyGenerator == Generator && Owner->LobbyWorld.IsValid())
				{
					Owner->LobbyWorld->GetTimerManager().SetTimer(Owner->TrackRetryTimer, Owner.Get(),
						&ThisClass::LoadLobbyTracks, 10.0f, false);
				}
			});
		}
	});
}

void UArenaMenuMusicSubsystem::HandleGameStateSet(AGameStateBase* GameState)
{
	if (LobbyState.IsValid())
	{
		LobbyState->OnLobbyStateChanged.RemoveAll(this);
	}
	LobbyState = Cast<AArenaLobbyGameState>(GameState);
	if (LobbyState.IsValid())
	{
		LobbyState->OnLobbyStateChanged.AddUObject(this, &ThisClass::RefreshLobbyMusic);
		RefreshLobbyMusic();
	}
}

void UArenaMenuMusicSubsystem::RefreshLobbyMusic()
{
	const AArenaLobbyGameState* State = LobbyState.Get();
	if (!State || !LobbyGenerator)
	{
		return;
	}
	if (State->IsLobbyClosed())
	{
		StopLobbyMusic();
		return;
	}

	const APlayerController* Controller = GetGameInstance()->GetFirstLocalPlayerController(LobbyWorld.Get());
	const APlayerState* Player = Controller ? Controller->GetPlayerState<APlayerState>() : nullptr;
	const bool bHost = Player && Player == State->GetHostPlayerState();
	LobbyGenerator->RequestReady(State->IsCountingDown() || (bHost ? State->AreAllPlayersReady() : State->IsPlayerReady(Player)));
}

void UArenaMenuMusicSubsystem::HandleWorldTearDown(UWorld* World)
{
	if (World == LobbyWorld.Get())
	{
		StopLobbyMusic();
	}
}

void UArenaMenuMusicSubsystem::StopLobbyMusic()
{
	if (!LobbyGenerator)
	{
		return;
	}
	FWorldDelegates::OnWorldBeginTearDown.RemoveAll(this);
	if (LobbyWorld.IsValid())
	{
		LobbyWorld->GameStateSetEvent.RemoveAll(this);
		LobbyWorld->GetTimerManager().ClearTimer(TrackRetryTimer);
	}
	if (LobbyState.IsValid())
	{
		LobbyState->OnLobbyStateChanged.RemoveAll(this);
	}
	if (IsValid(CurrentMusic))
	{
		CurrentMusic->Stop();
	}
	CurrentMusic = nullptr;
	LobbyGenerator.Reset();
	LobbyState.Reset();
	LobbyWorld.Reset();
}

void UArenaMenuMusicSubsystem::Deinitialize()
{
	StopLobbyMusic();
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
