// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/IAssetRegistry.h"
#include "Audio/ArenaAudioSettings.h"
#include "Audio/ArenaLobbyMusicWave.h"
#include "Audio/ArenaMenuMusicSet.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundWave.h"
#include "UObject/Package.h"
#include "UObject/UObjectIterator.h"

namespace ArenaMenuMusicTests
{
	constexpr const TCHAR* FrontEnd = TEXT("/Game/Maps/GameStartupMap");
	constexpr const TCHAR* Lobby = TEXT("/Game/Maps/Lobby");
	constexpr const TCHAR* Transition = TEXT("/Game/Maps/TransitionMap");
	constexpr const TCHAR* MidBridge = TEXT("/Game/Audio/Music/MUS_Ignition_MidBridge_Loop.MUS_Ignition_MidBridge_Loop");
	constexpr const TCHAR* LegacyLobbyLoop = TEXT("/Game/Audio/Lobby_Loop.Lobby_Loop");

	struct FStage
	{
		const TCHAR* Map;
		const TCHAR* Track;
		bool bLobby = false;
	};

	constexpr FStage Stages[] =
	{
		{FrontEnd, MidBridge},
		{FrontEnd, MidBridge},
		{Lobby, nullptr, true},
		{Transition, nullptr},
		{FrontEnd, MidBridge},
		{Transition, nullptr},
		{FrontEnd, MidBridge}
	};

	// Standalone only. Observe the actual playing components across travel, including any duplicates.
	class FCheckTravel : public IAutomationLatentCommand
	{
	public:
		explicit FCheckTravel(FAutomationTestBase* InTest)
			: Test(InTest)
		{
		}

		virtual bool Update() override
		{
			const FStage& Stage = Stages[Index];
			if (FPlatformTime::Seconds() > Deadline)
			{
				Test->AddError(FString::Printf(TEXT("Timed out waiting for music on %s"), Stage.Map));
				return true;
			}

			UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
			if (!World || !World->HasBegunPlay() || World->GetPackage()->GetName() != Stage.Map || World == PreviousWorld.Get())
			{
				return false;
			}

			if (!bCheckedArrival)
			{
				CheckArrival(Stage);
				bCheckedArrival = true;
			}
			if (Outgoing.IsValid() && Outgoing->IsPlaying())
			{
				return false;
			}
			if (Stage.bLobby && Current.IsValid())
			{
				const UArenaLobbyMusicWave* Wave = Cast<UArenaLobbyMusicWave>(Current->GetSound());
				if (Wave && !Wave->HasStarted())
				{
					return false;
				}
			}
			if (Stage.Track || Stage.bLobby)
			{
				Test->TestTrue(TEXT("Incoming music outlasts the crossfade"), Current.IsValid() && Current->IsPlaying());
			}

			++Index;
			if (Index == UE_ARRAY_COUNT(Stages))
			{
				return true;
			}
			PreviousWorld = World;
			bCheckedArrival = false;
			UGameplayStatics::OpenLevel(World, FName(Stages[Index].Map));
			return false;
		}

	private:
		void CheckArrival(const FStage& Stage)
		{
			UAudioComponent* Incoming = nullptr;
			for (TObjectIterator<UAudioComponent> It; It; ++It)
			{
				if (!It->IsPlaying() || !It->GetSound())
				{
					continue;
				}

				const FString Path = It->GetSound()->GetPathName();
				const bool bWarpath = It->GetSound()->IsA<UArenaLobbyMusicWave>();
				Test->TestFalse(TEXT("Legacy lobby music never plays"), Path == LegacyLobbyLoop);
				Test->TestFalse(TEXT("Warpath stops on lobby exit"), bWarpath && !Stage.bLobby);
				if ((Stage.Track && Path == Stage.Track) || (Stage.bLobby && bWarpath))
				{
					Test->TestNull(TEXT("No duplicate track"), Incoming);
					Incoming = *It;
				}
			}

			if (Stage.Track)
			{
				Test->TestNotNull(Stage.Track, Incoming);
			}
			if (Stage.bLobby)
			{
				Test->TestNotNull(TEXT("Procedural lobby music starts"), Incoming);
			}
			if (Index == 1)
			{
				Test->TestTrue(TEXT("Reloading the front end preserves playback"), Current.IsValid() && Current.Get() == Incoming);
			}
			else if (Index > 0 && Stages[Index - 1].Track)
			{
				Outgoing = Current;
				Test->TestTrue(TEXT("Previous track survives travel and fades out"),
					Outgoing.IsValid() && Outgoing->GetPlayState() == EAudioComponentPlayState::FadingOut);
			}
			Current = Incoming;
		}

		FAutomationTestBase* Test;
		const double Deadline = FPlatformTime::Seconds() + 60.0;
		int32 Index = 0;
		bool bCheckedArrival = false;
		TWeakObjectPtr<UWorld> PreviousWorld;
		TWeakObjectPtr<UAudioComponent> Current;
		TWeakObjectPtr<UAudioComponent> Outgoing;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaMenuMusicAssetsTest, "Arena.Audio.MenuMusic.Assets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FArenaMenuMusicAssetsTest::RunTest(const FString& Parameters)
{
	const UArenaMenuMusicSet* Music = GetDefault<UArenaAudioSettings>()->MenuMusic.LoadSynchronous();
	if (!TestNotNull(TEXT("Configured menu music set loads"), Music))
	{
		return false;
	}

	TestTrue(TEXT("Stage changes crossfade"), Music->CrossfadeSeconds > 0.0f);
	const TSoftObjectPtr<UWorld> StartupMap(FSoftObjectPath(TEXT("/Game/Maps/GameStartupMap.GameStartupMap")));
	const TSoftObjectPtr<UWorld> LobbyMap(FSoftObjectPath(TEXT("/Game/Maps/Lobby.Lobby")));
	const TSoftObjectPtr<USoundBase> Startup = Music->Tracks.FindRef(StartupMap);
	TestEqual(TEXT("Title theme"), Startup.ToString(), FString(ArenaMenuMusicTests::MidBridge));
	const UArenaAudioSettings* AudioSettings = GetDefault<UArenaAudioSettings>();
	TestTrue(TEXT("Lobby uses the interactive score"), AudioSettings->LobbyMusicMap == LobbyMap);
	TestFalse(TEXT("Lobby has no static track"), Music->Tracks.Contains(LobbyMap));
	TestEqual(TEXT("Lobby mix respects music volume"), GetPathNameSafe(AudioSettings->LobbyMusicClass.LoadSynchronous()),
		FString(TEXT("/Game/Audio/Classes/Music.Music")));

	// PlaySound2D has no component to enumerate in the travel test. Check the widget packages directly.
	const IAssetRegistry& Registry = IAssetRegistry::GetChecked();
	TArray<FName> Dependencies;
	TestTrue(TEXT("Startup widget is indexed"), Registry.GetDependencies(TEXT("/Game/UI/Menu/W_ArenaStartup"), Dependencies));
	TestFalse(TEXT("Startup widget no longer plays the legacy theme"), Dependencies.Contains(TEXT("/Game/Audio/MainMenu")));
	Dependencies.Reset();
	TestTrue(TEXT("Player list is indexed"), Registry.GetDependencies(TEXT("/Game/UI/Menu/Lobby/W_LobbyPlayerList"), Dependencies));
	TestFalse(TEXT("Player list no longer plays a second lobby track"), Dependencies.Contains(TEXT("/Game/Audio/Lobby_Loop")));

	Dependencies.Reset();
	TestTrue(TEXT("Music set is indexed"), Registry.GetDependencies(Music->GetPackage()->GetFName(), Dependencies));
	TestTrue(TEXT("Music set includes the startup track as a cook dependency"),
		Dependencies.Contains(Startup.ToSoftObjectPath().GetLongPackageFName()));
	TestFalse(TEXT("Music set no longer needs the legacy lobby pack"), Dependencies.Contains(TEXT("/Game/Audio/Lobby_Loop")));

	const USoundWave* Wave = Cast<USoundWave>(Startup.LoadSynchronous());
	if (!TestNotNull(TEXT("Menu loop loads as a SoundWave"), Wave))
	{
		return false;
	}

	TestTrue(TEXT("Full-track looping"), Wave->IsLooping());
	TestEqual(TEXT("Stereo"), Wave->NumChannels, 2);
	TestEqual(TEXT("Master sample rate"), Wave->GetImportedSampleRate(), 48000u);
	TestEqual(TEXT("Full-length 128 BPM loop"), Wave->Duration, 172.5f);
	TestEqual(TEXT("Music volume routing"), GetPathNameSafe(Wave->GetSoundClass()), FString(TEXT("/Game/Audio/Classes/Music.Music")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaLobbyMusicTimingTest, "Arena.Audio.MenuMusic.Warpath",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::ClientContext | EAutomationTestFlags::EngineFilter)

bool FArenaLobbyMusicTimingTest::RunTest(const FString& Parameters)
{
	const FString Manifest = FPaths::ProjectContentDir() / GetDefault<UArenaAudioSettings>()->LobbyMusicManifest;
	const FString Folder = FPaths::GetPath(Manifest);
	FArenaLobbyMusicGenerator Generator;
	if (!TestTrue(TEXT("Both PCM24 loops and all 16 overlay routes load"), Generator.LoadTracks(Manifest)))
	{
		return false;
	}

	// Compare the actual mixer output with independent reads of the original, 44-byte-header WAVs.
	const auto ReadFrame = [this, &Folder](const TCHAR* File, int32 Frame, float* Stereo)
	{
		TUniquePtr<FArchive> Reader(IFileManager::Get().CreateFileReader(*(Folder / File)));
		if (!Reader || Reader->TotalSize() < 44 + (Frame + 1) * 6)
		{
			AddError(FString::Printf(TEXT("Missing reference frame %d in %s"), Frame, File));
			return;
		}
		Reader->Seek(44 + Frame * 6);
		for (int32 Channel = 0; Channel < 2; ++Channel)
		{
			uint8 Bytes[3];
			Reader->Serialize(Bytes, 3);
			const int32 Value = static_cast<int8>(Bytes[2]) * 65536 + Bytes[1] * 256 + Bytes[0];
			Stereo[Channel] = static_cast<float>(Value) / 8388608.0f;
		}
	};

	int32 Cursor = 0;
	float Peak = 0.0f;
	const auto AdvanceTo = [&Generator, &Cursor, &Peak](int32 Frame)
	{
		float Block[1024];
		while (Cursor < Frame)
		{
			const int32 Frames = FMath::Min(512, Frame - Cursor);
			Generator.GetNextBuffer(Block, 2 * Frames);
			for (int32 Index = 0; Index < 2 * Frames; ++Index)
			{
				Peak = FMath::Max(Peak, FMath::Abs(Block[Index]));
			}
			Cursor += Frames;
		}
	};
	const auto CheckFrame = [&](int32 Frame, bool bReady, const TCHAR* Overlay, int32 OverlayFrame, float Gain = 1.0f)
	{
		AdvanceTo(Frame);
		float Main[2] = {};
		float Extra[2] = {};
		float Mixed[2] = {};
		ReadFrame(bReady ? TEXT("Ready_Loop.wav") : TEXT("Standby_Loop.wav"), Frame % 3840000, Main);
		if (Overlay)
		{
			ReadFrame(Overlay, OverlayFrame, Extra);
		}
		Generator.GetNextBuffer(Mixed, 2);
		++Cursor;
		for (int32 Channel = 0; Channel < 2; ++Channel)
		{
			const FString Label = FString::Printf(TEXT("PCM frame %d channel %d"), Frame, Channel);
			TestEqual(Label, Mixed[Channel], Main[Channel] + Extra[Channel] * Gain, 0.0f);
			Peak = FMath::Max(Peak, FMath::Abs(Mixed[Channel]));
		}
	};

	constexpr int32 Rate = 48000;
	CheckFrame(0, false, nullptr, 0);
	AdvanceTo(Rate);
	Generator.RequestReady(true);
	AdvanceTo(2 * Rate);
	Generator.RequestReady(false);
	CheckFrame(4 * Rate, false, nullptr, 0);

	// A request on the first two-bar downbeat starts midway through the first overlay.
	const TCHAR* First = TEXT("Transitions/Standby_to_Ready_01.wav");
	AdvanceTo(5 * Rate);
	Generator.RequestReady(true);
	CheckFrame(5 * Rate, true, First, 120000, 0.0f);
	Generator.RequestReady(false);
	CheckFrame(5 * Rate + 120, true, First, 120120, 0.25f);
	CheckFrame(5 * Rate + 240, true, First, 120240, 0.5f);
	CheckFrame(9 * Rate, true, TEXT("Transitions/Ready_to_Standby_01.wav"), 72000);
	CheckFrame(10 * Rate, false, TEXT("Transitions/Ready_to_Standby_01.wav"), 120000);

	// A late attack can still be cancelled before the cut.
	constexpr int32 Late = 19 * Rate + Rate / 2;
	const TCHAR* Forward = TEXT("Transitions/Standby_to_Ready_02.wav");
	AdvanceTo(Late);
	Generator.RequestReady(true);
	CheckFrame(Late, false, Forward, 96000, 0.0f);
	CheckFrame(Late + 120, false, Forward, 96120, 0.5f);
	CheckFrame(Late + 240, false, Forward, 96240);
	Generator.RequestReady(false);
	CheckFrame(Late + 361, false, Forward, 96361, 0.5f);
	CheckFrame(20 * Rate - 1, false, nullptr, 0);
	CheckFrame(20 * Rate, false, nullptr, 0);
	CheckFrame(22 * Rate, false, nullptr, 0);

	// A change between rendering the last frame and the downbeat still counts.
	AdvanceTo(30 * Rate);
	Generator.RequestReady(true);
	const TCHAR* Downbeat = TEXT("Transitions/Standby_to_Ready_03.wav");
	CheckFrame(30 * Rate, true, Downbeat, 120000, 0.0f);
	CheckFrame(30 * Rate + 240, true, Downbeat, 120240);

	// Unready during the tail, then ready again while the reverse overlay is audible.
	Generator.RequestReady(false);
	CheckFrame(31 * Rate, true, Downbeat, 168000);
	CheckFrame(34 * Rate, true, TEXT("Transitions/Ready_to_Standby_04.wav"), 72000);
	Generator.RequestReady(true);
	CheckFrame(35 * Rate, true, nullptr, 0);
	CheckFrame(40 * Rate, true, nullptr, 0);
	CheckFrame(49 * Rate, true, nullptr, 0);

	// Cancel exactly on the cut. Only a short release of the old overlay remains.
	Generator.RequestReady(false);
	const TCHAR* Reverse = TEXT("Transitions/Ready_to_Standby_05.wav");
	CheckFrame(50 * Rate - 1, true, Reverse, 119999);
	Generator.RequestReady(true);
	CheckFrame(50 * Rate, true, Reverse, 120000);
	CheckFrame(50 * Rate + 120, true, Reverse, 120120, 0.5f);
	CheckFrame(50 * Rate + 240, true, nullptr, 0);

	// Reversing a fade resumes at the matching frame and gain, without replaying the attack.
	AdvanceTo(56 * Rate);
	Generator.RequestReady(false);
	const TCHAR* Resume = TEXT("Transitions/Ready_to_Standby_06.wav");
	CheckFrame(58 * Rate, true, Resume, 24000);
	Generator.RequestReady(true);
	AdvanceTo(58 * Rate + 121);
	Generator.RequestReady(false);
	CheckFrame(58 * Rate + 121, true, Resume, 24121, 0.5f);
	CheckFrame(60 * Rate, false, Resume, 120000);
	CheckFrame(62 * Rate + Rate / 2, false, nullptr, 0);

	AdvanceTo(76 * Rate);
	Generator.RequestReady(true);
	const TCHAR* Wrap = TEXT("Transitions/Standby_to_Ready_08.wav");
	CheckFrame(79 * Rate, false, Wrap, 72000);
	CheckFrame(80 * Rate, true, Wrap, 120000);
	CheckFrame(80 * Rate + 800, true, Wrap, 120800);
	CheckFrame(83 * Rate, true, nullptr, 0);

	// Re-entering the same window after a full release must seek to the current route position.
	AdvanceTo(86 * Rate);
	Generator.RequestReady(false);
	const TCHAR* Restart = TEXT("Transitions/Ready_to_Standby_01.wav");
	CheckFrame(88 * Rate, true, Restart, 24000);
	Generator.RequestReady(true);
	CheckFrame(89 * Rate, true, nullptr, 0);
	Generator.RequestReady(false);
	CheckFrame(89 * Rate + 1, true, Restart, 72001, 0.0f);
	CheckFrame(90 * Rate, false, Restart, 120000);

	// Exercise all 16 cuts in both directions. Repeat with each return requested at the
	// downbeat, when only the second half of the transition is available.
	constexpr int32 Loop = 80 * Rate;
	constexpr int32 Interval = 5 * Rate;
	for (int32 Pass = 0; Pass < 4; ++Pass)
	{
		bool bReady = Pass % 2 == 1;
		const int32 Start = 2 * (Pass + 1) * Loop;
		Generator.RequestReady(bReady);
		CheckFrame(Start, bReady, nullptr, 0);
		for (int32 Cut = 1; Cut <= 16; ++Cut)
		{
			const int32 Frame = Start + Cut * Interval;
			const float Gain = !bReady && Cut % 2 == 1 ? 0.5f : 1.0f;
			const FString Clip = FString::Printf(TEXT("Transitions/%s_%02d.wav"),
				bReady ? TEXT("Ready_to_Standby") : TEXT("Standby_to_Ready"), (Cut + 1) / 2);
			if (bReady && Pass >= 2)
			{
				CheckFrame(Frame - 1, true, nullptr, 0);
				Generator.RequestReady(false);
				CheckFrame(Frame, false, *Clip, 120000, 0.0f);
				CheckFrame(Frame + 120, false, *Clip, 120120, 0.5f);
			}
			else
			{
				Generator.RequestReady(!bReady);
				CheckFrame(Frame - Rate, bReady, *Clip, 72000, Gain);
				CheckFrame(Frame - 1, bReady, *Clip, 119999, Gain);
				CheckFrame(Frame, !bReady, *Clip, 120000, Gain);
			}
			bReady = !bReady;
			CheckFrame(Frame + 240, bReady, *Clip, 120240, Gain);
			CheckFrame(Frame + Rate / 8, bReady, *Clip, 126000, Gain);
			CheckFrame(Frame + Rate, bReady, *Clip, 168000, Gain);
		}
	}
	TestTrue(TEXT("Both directions stay within PCM full scale"), Peak <= 1.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FArenaMenuMusicTravelTest, "Arena.Audio.MenuMusic.Travel",
	EAutomationTestFlags::ClientContext | EAutomationTestFlags::NonNullRHI | EAutomationTestFlags::EngineFilter)

bool FArenaMenuMusicTravelTest::RunTest(const FString& Parameters)
{
	UWorld* World = GEngine->GameViewport ? GEngine->GameViewport->GetWorld() : nullptr;
	if (!TestTrue(TEXT("Requires a standalone client at the startup map with audio enabled"),
		World && World->GetNetMode() == NM_Standalone && World->GetPackage()->GetName() == ArenaMenuMusicTests::FrontEnd && GEngine->UseSound()))
	{
		return false;
	}

	ADD_LATENT_AUTOMATION_COMMAND(ArenaMenuMusicTests::FCheckTravel(this));
	return true;
}

#endif
