// Copyright Ludens Studio. All Rights Reserved.

#pragma once

#include "Sound/SoundGenerator.h"
#include "Sound/SoundWaveProcedural.h"
#include <atomic>
#include "ArenaLobbyMusicWave.generated.h"

/** One render cursor for both main loops and the additive transition. Each file is published once. */
class ARENA_API FArenaLobbyMusicGenerator final : public ISoundGenerator
{
public:
	static constexpr int32 SampleRate = 48000;
	// Warpath's files are routed by four-bar phrase, but either two-bar downbeat is a cut.
	static constexpr int32 BarFrames = 4 * 60 * SampleRate / 96;
	static constexpr int32 SwitchFrames = 2 * BarFrames;
	static constexpr int32 SegmentFrames = 4 * BarFrames;
	static constexpr int32 SegmentCount = 8;
	static constexpr int32 LoopFrames = SegmentFrames * SegmentCount;
	static constexpr int32 HalfOverlayFrames = BarFrames;
	static constexpr int32 LateFadeFrames = SampleRate / 200;

	/** Call from a single loader thread. Missing clips can be retried without resetting playback. */
	bool LoadTracks(const FString& ManifestPath);

	void RequestReady(bool bReady) { bRequestedReady.store(bReady); }
	bool HasStarted() const { return bStarted.load(); }
	virtual int32 OnGenerateAudio(float* OutAudio, int32 NumSamples) override;
	virtual int32 GetNumChannels() const override { return 2; }

private:
#if WITH_DEV_AUTOMATION_TESTS
	friend class FArenaLobbyReadyNetworkTest;
#endif

	struct FClip
	{
		bool Load(const FString& Path, int32 ExpectedFrames);
		TArray<uint8> File;
		std::atomic<const uint8*> Samples = nullptr;
	};

	void UpdateTransition(int32 FrameInWindow);

	FClip Loops[2];
	FClip Overlays[2][SegmentCount];
	float MidpointToReadyGain = 0.0f;
	std::atomic<bool> bLoaded = false;
	std::atomic<bool> bRequestedReady = false;
	std::atomic<bool> bStarted = false;

	// Render thread only. The overlay spans one bar on either side of the cut.
	bool bPlayingReady = false;
	bool bFadingOutOverlay = false;
	bool bMidpointReturn = false;
	int32 LoopFrame = 0;
	const uint8* Overlay = nullptr;
	float OverlayGain = 1.0f;
	int32 OverlayFrame = 0;
	int32 FadeFramesRemaining = 0;
};

/** A single, world-bound procedural source. The audio thread never reads a UObject or a file. */
UCLASS(Transient)
class ARENA_API UArenaLobbyMusicWave : public USoundWaveProcedural
{
	GENERATED_BODY()

public:
	void Initialize(USoundClass* MusicClass, TSharedRef<FArenaLobbyMusicGenerator> InGenerator);
	bool HasStarted() const { return Generator && Generator->HasStarted(); }

	virtual Audio::EAudioMixerStreamDataFormat::Type GetGeneratedPCMDataFormat() const override;
	virtual ISoundGeneratorPtr CreateSoundGenerator(const FSoundGeneratorInitParams& InParams) override;

private:
	TSharedPtr<FArenaLobbyMusicGenerator> Generator;
};
