// Copyright Ludens Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "AssetRegistry/IAssetRegistry.h"
#include "Audio/ArenaAudioSettings.h"
#include "Audio/ArenaMenuMusicSet.h"
#include "Components/AudioComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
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
	constexpr const TCHAR* LobbyLoop = TEXT("/Game/Audio/Lobby_Loop.Lobby_Loop");

	struct FStage
	{
		const TCHAR* Map;
		const TCHAR* Track;
	};

	constexpr FStage Stages[] =
	{
		{FrontEnd, MidBridge},
		{FrontEnd, MidBridge},
		{Lobby, LobbyLoop},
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
			if (Stage.Track)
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
				if (Stage.Track && Path == Stage.Track)
				{
					Test->TestNull(TEXT("No duplicate track"), Incoming);
					Incoming = *It;
				}
			}

			if (Stage.Track)
			{
				Test->TestNotNull(Stage.Track, Incoming);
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
	TestEqual(TEXT("Lobby keeps its original track"), Music->Tracks.FindRef(LobbyMap).ToString(), FString(ArenaMenuMusicTests::LobbyLoop));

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
	TestTrue(TEXT("Music set includes both tracks as cook dependencies"),
		Dependencies.Contains(Startup.ToSoftObjectPath().GetLongPackageFName()) && Dependencies.Contains(TEXT("/Game/Audio/Lobby_Loop")));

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
