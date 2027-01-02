#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TimerManager.h"
#include "HalloramaTypes.h"
#include "HalloramaCutsceneSubsystem.generated.h"

class UHalloramaWorldStateSubsystem;
class UHalloramaDeadlineSubsystem;
class UAudioComponent;
class FHalloramaTraceLogger;

struct HALLORAMAPROTO_API FHalloramaCutsceneMusic
{
	FString Track;
	double FadeInSec = 0.0;
	double FadeOutSec = 0.0;
	FString EndBehavior = TEXT("Stop"); // Stop | Fade_Out | Carry_To_Gameplay
	bool bAutoDuck = false;
	double Volume = 1.0;
	bool bLoop = false;
};

struct HALLORAMAPROTO_API FHalloramaDialogueCue
{
	FString CueId;
	FString Speaker;
	FString Text;
	double AtSec = 0.0;
	double DurationSec = 1.0;
	bool bSkipIfAbsent = false;
	FString FaceAnim;
	double FaceOffsetSec = 0.0;
	TArray<FString> RequiredEntities;
	bool bHasCondition = false;
	FHalloramaVarCondition Condition;
	FString AudioRef;
};

struct HALLORAMAPROTO_API FHalloramaCameraCue
{
	FString CueId;
	double AtSec = 0.0;
	FString ShotType;
	FString FocusEntityId;
};

struct HALLORAMAPROTO_API FHalloramaWorldVarTrigger
{
	double AtSec = 0.0;
	FName VarKey;
	uint8 SetValue = 0;
	FString Reason;
};

struct HALLORAMAPROTO_API FHalloramaCutsceneDefinition
{
	FString CutsceneId;
	FString DistrictId;
	double DurationSec = 1.0;
	FHalloramaCutsceneMusic Music;
	TArray<FHalloramaDialogueCue> DialogueCues;
	TArray<FHalloramaCameraCue> CameraCues;
	TArray<FHalloramaWorldVarTrigger> WorldVarTriggers;
};

struct HALLORAMAPROTO_API FHalloramaEntityPresenceInfo
{
	FString EntityId;
	FName WorldVarKey;
	TMap<uint8, bool> StateVisible;
};

DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnHalloramaDialogueCueFired, const FString& /*CueId*/, const FString& /*Speaker*/, const FString& /*Text*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnHalloramaDialogueCueEnded, const FString& /*CueId*/);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnHalloramaFaceLayerTriggered, const FString& /*Speaker*/, const FString& /*FaceAnim*/, double /*FireSec*/);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnHalloramaMusicDuckChanged, bool /*bDucked*/);
DECLARE_MULTICAST_DELEGATE_FourParams(FOnHalloramaCutsceneStateChanged, const FString& /*CutsceneId*/, bool /*bPlaying*/, double /*DurationSec*/, bool /*bAutoDuck*/);

/**
 * Master-clock T_cs Cutscene Sequencer (zero Tick polling).
 *
 * - Reads data/cutscenes/*.json and entity visibility/world_var maps one-way.
 * - Chronologically sorts all due events in (PrevCursor, NewCursor] so negative
 *   face_offset_sec cues ALWAYS fire before dialogue even on large step jumps.
 * - Auto-releases music ducking once no spoken dialogue cue is active.
 * - Auto-completes at duration_sec, emitting music.end_behavior and resuming T_m timers.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaCutsceneSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	bool LoadCutscenesFromDir(const FString& CutscenesDir, FString& OutError);
	bool LoadEntityPresenceFromDir(const FString& EntitiesDir, FString& OutError);

	void SetDependenciesForTest(
		UHalloramaWorldStateSubsystem* InWS,
		UHalloramaDeadlineSubsystem* InDL,
		TSharedPtr<FHalloramaTraceLogger> InLogger = nullptr
	);

	bool PlayCutscene(const FString& CutsceneId, FString& OutError);
	bool AdvanceCutscene(double DeltaSec, FString& OutError);
	bool StopCutscene(const FString& Reason = TEXT("manual_stop"));

	bool IsPlaying() const { return bIsPlaying; }
	FString GetActiveCutsceneId() const { return ActiveCutsceneId; }
	double GetCursorSec() const { return CursorSec; }
	bool IsMusicDucked() const { return bMusicDucked; }
	FString GetLastMusicEndBehavior() const { return LastMusicEndBehavior; }
	double GetComputedMusicGain() const;
	double GetLastAppliedMusicGain() const { return LastAppliedMusicGain; }

	FOnHalloramaDialogueCueFired OnDialogueCueFired;
	FOnHalloramaDialogueCueEnded OnDialogueCueEnded;
	FOnHalloramaFaceLayerTriggered OnFaceLayerTriggered;
	FOnHalloramaMusicDuckChanged OnMusicDuckChanged;
	FOnHalloramaCutsceneStateChanged OnCutsceneStateChanged;

private:
	static bool IsLiveGameplayWorld();
	void StartLivePlaybackTimer();
	void ClearLivePlaybackTimer();
	void HandleLiveAdvanceStep();
	void TryStartMusicAudio(const FHalloramaCutsceneDefinition& Def);
	void TryPlayDialogueAudio(const FHalloramaDialogueCue& Cue);
	void ApplyMusicEnvelopeGain();
	void FinalizeMusicAudio(const FString& EndBehavior);
	static FString RepoAudioPathToUePath(const FString& RepoAudioPath);
	UHalloramaWorldStateSubsystem* ResolveWorldState() const;
	UHalloramaDeadlineSubsystem* ResolveDeadlineSubsystem() const;
	bool IsEntityAbsent(const FString& EntityId, FString& OutReason) const;
	bool ShouldSkipDialogueCue(const FHalloramaDialogueCue& Cue, FString& OutReason) const;
	void SetMusicDucked(bool bNewDucked, double AtSec);
	void DispatchEventsInRange(double RangeStart, bool bIncludeStart, double RangeEnd);

	TMap<FString, FHalloramaCutsceneDefinition> Cutscenes;
	TMap<FString, FHalloramaEntityPresenceInfo> EntityPresence;

	bool bIsPlaying = false;
	FString ActiveCutsceneId;
	double CursorSec = 0.0;
	bool bMusicDucked = false;
	FString LastMusicEndBehavior;
	double LastAppliedMusicGain = 0.0;
	FTimerHandle LiveAdvanceTimerHandle;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> MusicAudioComponent;

	UPROPERTY(Transient)
	TObjectPtr<UAudioComponent> DialogueAudioComponent;

	// Deduplication sets for the currently playing cutscene
	TSet<FString> FiredEvents;
	// Active dialogue cue end timestamps for auto-duck release
	TMap<FString, double> ActiveDialogueEndTimes;

	TWeakObjectPtr<UHalloramaWorldStateSubsystem> WorldStateOverride;
	TWeakObjectPtr<UHalloramaDeadlineSubsystem> DeadlineOverride;
	TSharedPtr<FHalloramaTraceLogger> TraceLogger;
};
