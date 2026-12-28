// Copyright Ludens Studio. All Rights Reserved.

#include "Audio/ArenaLobbyMusicWave.h"

#include "ArenaLogChannels.h"
#include "Audio.h"
#include "Dom/JsonObject.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Sound/SoundClass.h"

namespace ArenaLobbyMusic
{
	// Sign-extend before scaling. All signed 24-bit samples are exactly representable in float.
	static float ReadPCM24(const uint8* Sample)
	{
		const int32 Bits = Sample[0] | (Sample[1] << 8) | (Sample[2] << 16);
		return static_cast<float>((Bits ^ 0x800000) - 0x800000) / 8388608.0f;
	}

	// Mid-phrase returns can sum above full scale. Roll off only the peaks, preserving stereo balance.
	static void ProtectReturnPeak(float& Left, float& Right)
	{
		constexpr float Knee = 0.9f;
		constexpr float Headroom = 1.0f - Knee;
		const float Peak = FMath::Max(FMath::Abs(Left), FMath::Abs(Right));
		if (Peak > Knee)
		{
			const float Excess = Peak - Knee;
			const float Scale = (Knee + Headroom * Excess / (Headroom + Excess)) / Peak;
			Left *= Scale;
			Right *= Scale;
		}
	}
}

bool FArenaLobbyMusicGenerator::FClip::Load(const FString& Path, int32 ExpectedFrames)
{
	if (Samples.load())
	{
		return true;
	}

	FWaveModInfo Info;
	if (!FFileHelper::LoadFileToArray(File, *Path) || File.Num() < 44
		|| !Info.ReadWaveInfo(File.GetData(), File.Num())
		|| *Info.pFormatTag != FWaveModInfo::WAVE_INFO_FORMAT_PCM || *Info.pSamplesPerSec != SampleRate
		|| *Info.pChannels != 2 || *Info.pBitsPerSample != 24 || *Info.pBlockAlign != 6
		|| Info.SampleDataSize != static_cast<uint32>(ExpectedFrames * 6))
	{
		UE_LOG(LogArena, Warning, TEXT("Missing or invalid 48 kHz stereo PCM24 lobby track: %s"), *Path);
		File.Empty();
		return false;
	}

	// After publication the underlying bytes are immutable for the lifetime of the generator.
	Samples.store(Info.SampleDataStart);
	return true;
}

bool FArenaLobbyMusicGenerator::LoadTracks(const FString& ManifestPath)
{
	FString Json;
	TSharedPtr<FJsonObject> Manifest;
	const TSharedPtr<FJsonObject>* Switching = nullptr;
	float ToReadyGain = 0.0f;
	if (!FFileHelper::LoadFileToString(Json, *ManifestPath)
		|| !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Json), Manifest)
		|| !Manifest || Manifest->GetIntegerField(TEXT("sampleRateHz")) != SampleRate
		|| Manifest->GetIntegerField(TEXT("framesPerBar")) != BarFrames
		|| Manifest->GetIntegerField(TEXT("framesPerSegment")) != SegmentFrames
		|| Manifest->GetIntegerField(TEXT("loopFrames")) != LoopFrames
		|| Manifest->GetIntegerField(TEXT("transitionFrames")) != 2 * HalfOverlayFrames
		|| !Manifest->TryGetObjectField(TEXT("switching"), Switching)
		|| (*Switching)->GetIntegerField(TEXT("barsPerSwitch")) != SwitchFrames / BarFrames
		|| !(*Switching)->TryGetNumberField(TEXT("midpointToReadyGain"), ToReadyGain)
		|| !FMath::IsWithinInclusive(ToReadyGain, 0.0f, 1.0f))
	{
		UE_LOG(LogArena, Warning, TEXT("Invalid lobby music manifest: %s"), *ManifestPath);
		return false;
	}

	const FString Folder = FPaths::GetPath(ManifestPath);
	const TSharedPtr<FJsonObject>& Main = Manifest->GetObjectField(TEXT("loops"));
	if (!Main)
	{
		return false;
	}
	const bool bStandbyLoaded = Loops[0].Load(Folder / Main->GetStringField(TEXT("Standby")), LoopFrames);
	const bool bReadyLoaded = Loops[1].Load(Folder / Main->GetStringField(TEXT("Ready")), LoopFrames);

	int32 LoadedRoutes = 0;
	bool Seen[2][SegmentCount] = {};
	for (const TSharedPtr<FJsonValue>& Value : Manifest->GetArrayField(TEXT("routes")))
	{
		const TSharedPtr<FJsonObject>& Route = Value->AsObject();
		if (!Route)
		{
			continue;
		}
		const int32 Segment = Route->GetIntegerField(TEXT("fromSegment")) - 1;
		const FString From = Route->GetStringField(TEXT("fromState"));
		const bool bFromReady = From == TEXT("Ready");
		if (Segment < 0 || Segment >= SegmentCount || Seen[bFromReady][Segment]
			|| (!bFromReady && From != TEXT("Standby"))
			|| Route->GetStringField(TEXT("toState")) != (bFromReady ? TEXT("Standby") : TEXT("Ready"))
			|| Route->GetIntegerField(TEXT("targetStartFrame")) != (Segment + 1) * SegmentFrames % LoopFrames
			|| Route->GetIntegerField(TEXT("overlayStartFrameInSegment")) != SegmentFrames - HalfOverlayFrames)
		{
			continue;
		}
		Seen[bFromReady][Segment] = true;
		if (Overlays[bFromReady][Segment].Load(Folder / Route->GetStringField(TEXT("asset")), 2 * HalfOverlayFrames))
		{
			++LoadedRoutes;
		}
	}

	// Publish the mix setting once. A retry may fill missing clips during playback.
	if (!bLoaded.load() && (bStandbyLoaded || bReadyLoaded))
	{
		MidpointToReadyGain = ToReadyGain;
		bLoaded.store(true);
	}
	return bStandbyLoaded && bReadyLoaded && LoadedRoutes == 2 * SegmentCount;
}

void FArenaLobbyMusicGenerator::UpdateTransition(int32 FrameInWindow)
{
	// The pre-roll is provisional. Decide the main track when rendering the downbeat,
	// including a request received between two buffers on either side of the cut.
	const bool bTargetReady = bRequestedReady.load();
	const bool bSwitch = bTargetReady != bPlayingReady && Loops[bTargetReady].Samples.load();
	const bool bAtCut = FrameInWindow == 0;
	bFadingOutOverlay = !bSwitch;
	if (bSwitch && !Overlay)
	{
		// Both cuts use the outgoing phrase's clip, including a request exactly at loop wrap.
		const int32 SourceFrame = bAtCut ? (LoopFrame + LoopFrames - 1) % LoopFrames : LoopFrame;
		Overlay = Overlays[bPlayingReady][SourceFrame / SegmentFrames].Samples.load();
		// Latch the direction before the main track changes. The quieter return needs its full attack and tail.
		const bool bMidpoint = SourceFrame % SegmentFrames < SwitchFrames;
		bMidpointReturn = bMidpoint && bPlayingReady;
		OverlayGain = bMidpoint && !bPlayingReady ? MidpointToReadyGain : 1.0f;
		OverlayFrame = bAtCut ? HalfOverlayFrames : FrameInWindow - (SwitchFrames - HalfOverlayFrames);
		FadeFramesRemaining = OverlayFrame > 0 ? LateFadeFrames : 0;
	}
	if (bAtCut && bSwitch)
	{
		bPlayingReady = bTargetReady;
	}
}

int32 FArenaLobbyMusicGenerator::OnGenerateAudio(float* OutAudio, int32 NumSamples)
{
	if (!bLoaded.load())
	{
		FMemory::Memzero(OutAudio, NumSamples * sizeof(float));
		return NumSamples;
	}

	if (!bStarted.load())
	{
		const bool bTargetReady = bRequestedReady.load();
		bPlayingReady = Loops[bTargetReady].Samples.load() ? bTargetReady : !bTargetReady;
		bStarted.store(true);
	}

	const uint8* Main = Loops[bPlayingReady].Samples.load();
	constexpr int32 OverlayStart = SwitchFrames - HalfOverlayFrames;

	if (NumSamples % 2 != 0)
	{
		OutAudio[NumSamples - 1] = 0.0f;
	}
	for (int32 Sample = 0; Sample + 1 < NumSamples; Sample += 2)
	{
		const int32 FrameInWindow = LoopFrame % SwitchFrames;
		// Recheck each buffer in the lead-in and both timing boundaries even inside a buffer.
		if (FrameInWindow == 0 || FrameInWindow == OverlayStart || (Sample == 0 && FrameInWindow > OverlayStart))
		{
			UpdateTransition(FrameInWindow);
			Main = Loops[bPlayingReady].Samples.load();
		}

		const uint8* Stereo = Main + LoopFrame * 6;
		OutAudio[Sample] = ArenaLobbyMusic::ReadPCM24(Stereo);
		OutAudio[Sample + 1] = ArenaLobbyMusic::ReadPCM24(Stereo + 3);
		if (Overlay)
		{
			const float Gain = OverlayGain * (1.0f - static_cast<float>(FadeFramesRemaining) / LateFadeFrames);
			const uint8* Extra = Overlay + OverlayFrame * 6;
			OutAudio[Sample] += Gain * ArenaLobbyMusic::ReadPCM24(Extra);
			OutAudio[Sample + 1] += Gain * ArenaLobbyMusic::ReadPCM24(Extra + 3);
			if (bMidpointReturn)
			{
				ArenaLobbyMusic::ProtectReturnPeak(OutAudio[Sample], OutAudio[Sample + 1]);
			}

			// A renewed request during release reverses the ramp without losing phase.
			FadeFramesRemaining = FMath::Max(0, FadeFramesRemaining + (bFadingOutOverlay ? 1 : -1));
			++OverlayFrame;
			if (OverlayFrame == 2 * HalfOverlayFrames || FadeFramesRemaining >= LateFadeFrames)
			{
				Overlay = nullptr;
			}
		}

		LoopFrame = (LoopFrame + 1) % LoopFrames;
	}
	return NumSamples;
}

void UArenaLobbyMusicWave::Initialize(USoundClass* MusicClass, TSharedRef<FArenaLobbyMusicGenerator> InGenerator)
{
	Generator = InGenerator;
	SoundClassObject = MusicClass;
	NumChannels = 2;
	SetSampleRate(FArenaLobbyMusicGenerator::SampleRate);
	Duration = INDEFINITELY_LOOPING_DURATION;
	bLooping = true;
	bCanProcessAsync = true;
	VirtualizationMode = EVirtualizationMode::PlayWhenSilent;
}

Audio::EAudioMixerStreamDataFormat::Type UArenaLobbyMusicWave::GetGeneratedPCMDataFormat() const
{
	return Audio::EAudioMixerStreamDataFormat::Float;
}

ISoundGeneratorPtr UArenaLobbyMusicWave::CreateSoundGenerator(const FSoundGeneratorInitParams& InParams)
{
	return Generator;
}
