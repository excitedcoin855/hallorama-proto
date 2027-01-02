#include "HalloramaCutsceneSubsystem.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaDeadlineSubsystem.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaProtoModule.h"
#include "Components/AudioComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Sound/SoundBase.h"

namespace
{
	enum class ECutsceneEventKind : uint8
	{
		WorldVarTrigger = 0,
		CameraCue = 1,
		FaceLayer = 2,
		DialogueStart = 3,
		DialogueEnd = 4
	};

	struct FCutsceneScheduledEvent
	{
		double Timestamp = 0.0;
		ECutsceneEventKind Kind = ECutsceneEventKind::DialogueStart;
		int32 Index = 0;
		FString EventKey;
	};
}

void UHalloramaCutsceneSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHalloramaWorldStateSubsystem>();
	Collection.InitializeDependency<UHalloramaDeadlineSubsystem>();
	TraceLogger = FHalloramaTraceLogger::GetDefault();

	FString Err;
	const FString Root = HalloramaRepoPaths::GetRepoRoot();
	if (!LoadEntityPresenceFromDir(FPaths::Combine(Root, TEXT("data"), TEXT("entities")), Err))
	{
		UE_LOG(LogHallorama, Warning, TEXT("CutsceneSubsystem entity presence load warning: %s"), *Err);
	}
	if (!LoadCutscenesFromDir(FPaths::Combine(Root, TEXT("data"), TEXT("cutscenes")), Err))
	{
		UE_LOG(LogHallorama, Error, TEXT("CutsceneSubsystem failed loading cutscenes: %s"), *Err);
	}
}

void UHalloramaCutsceneSubsystem::Deinitialize()
{
	if (bIsPlaying)
	{
		StopCutscene(TEXT("deinitialize"));
	}
	Super::Deinitialize();
}

void UHalloramaCutsceneSubsystem::SetDependenciesForTest(
	UHalloramaWorldStateSubsystem* InWS,
	UHalloramaDeadlineSubsystem* InDL,
	TSharedPtr<FHalloramaTraceLogger> InLogger
)
{
	WorldStateOverride = InWS;
	DeadlineOverride = InDL;
	TraceLogger = InLogger.IsValid() ? InLogger : FHalloramaTraceLogger::GetDefault();
}

UHalloramaWorldStateSubsystem* UHalloramaCutsceneSubsystem::ResolveWorldState() const
{
	if (UHalloramaWorldStateSubsystem* Override = WorldStateOverride.Get())
	{
		return Override;
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		return GI->GetSubsystem<UHalloramaWorldStateSubsystem>();
	}
	return nullptr;
}

UHalloramaDeadlineSubsystem* UHalloramaCutsceneSubsystem::ResolveDeadlineSubsystem() const
{
	if (UHalloramaDeadlineSubsystem* Override = DeadlineOverride.Get())
	{
		return Override;
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		return GI->GetSubsystem<UHalloramaDeadlineSubsystem>();
	}
	return nullptr;
}

bool UHalloramaCutsceneSubsystem::LoadEntityPresenceFromDir(const FString& EntitiesDir, FString& OutError)
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(EntitiesDir, TEXT("*.json")), true, false);
	Files.Sort();

	EntityPresence.Empty();
	for (const FString& FileName : Files)
	{
		const FString FullPath = FPaths::Combine(EntitiesDir, FileName);
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *FullPath))
		{
			OutError = FString::Printf(TEXT("Failed reading entity file: %s"), *FullPath);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("Invalid JSON in entity file: %s"), *FullPath);
			return false;
		}

		FHalloramaEntityPresenceInfo Info;
		Info.EntityId = Root->GetStringField(TEXT("entity_id"));
		FString VarStr;
		if (Root->TryGetStringField(TEXT("world_var"), VarStr) && !VarStr.IsEmpty())
		{
			Info.WorldVarKey = FName(*VarStr);
		}
		const TSharedPtr<FJsonObject>* StatesPtr = nullptr;
		if (Root->TryGetObjectField(TEXT("states"), StatesPtr) && StatesPtr)
		{
			for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*StatesPtr)->Values)
			{
				if (!Pair.Value.IsValid() || Pair.Value->Type != EJson::Object)
				{
					continue;
				}
				const TSharedPtr<FJsonObject> SlotObj = Pair.Value->AsObject();
				const uint8 SVal = static_cast<uint8>(FMath::RoundToInt(SlotObj->GetNumberField(TEXT("state_value"))));
				bool bVis = true;
				SlotObj->TryGetBoolField(TEXT("visible"), bVis);
				Info.StateVisible.Add(SVal, bVis);
			}
		}
		EntityPresence.Add(Info.EntityId, Info);
	}
	return true;
}

bool UHalloramaCutsceneSubsystem::LoadCutscenesFromDir(const FString& CutscenesDir, FString& OutError)
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(CutscenesDir, TEXT("*.json")), true, false);
	Files.Sort();

	if (Files.Num() == 0)
	{
		OutError = FString::Printf(TEXT("No cutscene JSON files found in %s"), *CutscenesDir);
		return false;
	}

	Cutscenes.Empty();
	for (const FString& FileName : Files)
	{
		const FString FullPath = FPaths::Combine(CutscenesDir, FileName);
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *FullPath))
		{
			OutError = FString::Printf(TEXT("Failed reading cutscene file: %s"), *FullPath);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("Invalid JSON in cutscene file: %s"), *FullPath);
			return false;
		}

		FHalloramaCutsceneDefinition Def;
		Def.CutsceneId = Root->GetStringField(TEXT("cutscene_id"));
		Def.DistrictId = Root->GetStringField(TEXT("district_id"));
		Def.DurationSec = Root->GetNumberField(TEXT("duration_sec"));

		const TSharedPtr<FJsonObject>* MusicPtr = nullptr;
		if (Root->TryGetObjectField(TEXT("music"), MusicPtr) && MusicPtr)
		{
			Def.Music.Track = (*MusicPtr)->GetStringField(TEXT("track"));
			Def.Music.FadeInSec = (*MusicPtr)->GetNumberField(TEXT("fade_in_sec"));
			Def.Music.FadeOutSec = (*MusicPtr)->GetNumberField(TEXT("fade_out_sec"));
			Def.Music.EndBehavior = (*MusicPtr)->GetStringField(TEXT("end_behavior"));
			(*MusicPtr)->TryGetBoolField(TEXT("auto_duck"), Def.Music.bAutoDuck);
			(*MusicPtr)->TryGetNumberField(TEXT("volume"), Def.Music.Volume);
			(*MusicPtr)->TryGetBoolField(TEXT("loop"), Def.Music.bLoop);
		}

		const TArray<TSharedPtr<FJsonValue>>* DialoguePtr = nullptr;
		if (Root->TryGetArrayField(TEXT("dialogue_cues"), DialoguePtr) && DialoguePtr)
		{
			for (const TSharedPtr<FJsonValue>& Val : *DialoguePtr)
			{
				if (!Val.IsValid() || Val->Type != EJson::Object) continue;
				const TSharedPtr<FJsonObject> Obj = Val->AsObject();
				FHalloramaDialogueCue Cue;
				Cue.CueId = Obj->GetStringField(TEXT("cue_id"));
				Cue.Speaker = Obj->GetStringField(TEXT("speaker"));
				Cue.Text = Obj->GetStringField(TEXT("text"));
				Cue.AtSec = Obj->GetNumberField(TEXT("at_sec"));
				Cue.DurationSec = Obj->GetNumberField(TEXT("duration_sec"));
				Obj->TryGetBoolField(TEXT("skip_if_absent"), Cue.bSkipIfAbsent);
				Obj->TryGetStringField(TEXT("face_anim"), Cue.FaceAnim);
				Obj->TryGetNumberField(TEXT("face_offset_sec"), Cue.FaceOffsetSec);
				Obj->TryGetStringField(TEXT("audio_ref"), Cue.AudioRef);

				const TArray<TSharedPtr<FJsonValue>>* ReqPtr = nullptr;
				if (Obj->TryGetArrayField(TEXT("required_entities"), ReqPtr) && ReqPtr)
				{
					for (const TSharedPtr<FJsonValue>& EVal : *ReqPtr)
					{
						Cue.RequiredEntities.Add(EVal->AsString());
					}
				}
				const TSharedPtr<FJsonObject>* CondPtr = nullptr;
				if (Obj->TryGetObjectField(TEXT("condition"), CondPtr) && CondPtr)
				{
					Cue.bHasCondition = true;
					Cue.Condition.VarKey = FName(*(*CondPtr)->GetStringField(TEXT("var")));
					Cue.Condition.Op = (*CondPtr)->GetStringField(TEXT("op"));
					Cue.Condition.Value = static_cast<uint8>(FMath::RoundToInt((*CondPtr)->GetNumberField(TEXT("value"))));
				}
				Def.DialogueCues.Add(Cue);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* CamPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("camera_cues"), CamPtr) && CamPtr)
		{
			for (const TSharedPtr<FJsonValue>& Val : *CamPtr)
			{
				if (!Val.IsValid() || Val->Type != EJson::Object) continue;
				const TSharedPtr<FJsonObject> Obj = Val->AsObject();
				FHalloramaCameraCue Cam;
				Cam.CueId = Obj->GetStringField(TEXT("cue_id"));
				Cam.AtSec = Obj->GetNumberField(TEXT("at_sec"));
				Cam.ShotType = Obj->GetStringField(TEXT("shot_type"));
				Obj->TryGetStringField(TEXT("focus_entity_id"), Cam.FocusEntityId);
				Def.CameraCues.Add(Cam);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* TrigPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("world_var_triggers"), TrigPtr) && TrigPtr)
		{
			for (const TSharedPtr<FJsonValue>& Val : *TrigPtr)
			{
				if (!Val.IsValid() || Val->Type != EJson::Object) continue;
				const TSharedPtr<FJsonObject> Obj = Val->AsObject();
				const TSharedPtr<FJsonObject>* EffPtr = nullptr;
				if (!Obj->TryGetObjectField(TEXT("effect"), EffPtr) || !EffPtr) continue;
				FHalloramaWorldVarTrigger Trig;
				Trig.AtSec = Obj->GetNumberField(TEXT("at_sec"));
				Trig.VarKey = FName(*(*EffPtr)->GetStringField(TEXT("var")));
				Trig.SetValue = static_cast<uint8>(FMath::RoundToInt((*EffPtr)->GetNumberField(TEXT("set_value"))));
				(*EffPtr)->TryGetStringField(TEXT("reason"), Trig.Reason);
				Def.WorldVarTriggers.Add(Trig);
			}
		}

		Cutscenes.Add(Def.CutsceneId, Def);
	}
	return true;
}

bool UHalloramaCutsceneSubsystem::IsEntityAbsent(const FString& EntityId, FString& OutReason) const
{
	const FHalloramaEntityPresenceInfo* Info = EntityPresence.Find(EntityId);
	if (!Info)
	{
		return false;
	}
	if (Info->WorldVarKey.IsNone())
	{
		return false;
	}
	UHalloramaWorldStateSubsystem* WS = ResolveWorldState();
	if (!WS)
	{
		return false;
	}
	const uint8 StateVal = WS->GetVar(Info->WorldVarKey);
	// Data-driven absence rule: Broken_2 (value == 2) OR state slot visible == false.
	if (StateVal == 2)
	{
		OutReason = TEXT("entity_broken_2");
		return true;
	}
	if (const bool* VisPtr = Info->StateVisible.Find(StateVal))
	{
		if (!(*VisPtr))
		{
			OutReason = TEXT("entity_visible_false");
			return true;
		}
	}
	return false;
}

bool UHalloramaCutsceneSubsystem::ShouldSkipDialogueCue(const FHalloramaDialogueCue& Cue, FString& OutReason) const
{
	for (const FString& EntityId : Cue.RequiredEntities)
	{
		FString AbsentReason;
		if (IsEntityAbsent(EntityId, AbsentReason))
		{
			OutReason = FString::Printf(TEXT("entity_absent:%s(%s)"), *EntityId, *AbsentReason);
			return true;
		}
	}
	if (Cue.bHasCondition)
	{
		if (UHalloramaWorldStateSubsystem* WS = ResolveWorldState())
		{
			if (!Cue.Condition.Evaluate(WS->GetVar(Cue.Condition.VarKey)))
			{
				OutReason = TEXT("condition_false");
				return true;
			}
		}
	}
	return false;
}

void UHalloramaCutsceneSubsystem::SetMusicDucked(bool bNewDucked, double AtSec)
{
	if (bMusicDucked == bNewDucked)
	{
		return;
	}
	bMusicDucked = bNewDucked;
	if (!TraceLogger.IsValid())
	{
		TraceLogger = FHalloramaTraceLogger::GetDefault();
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("cutscene_id"), ActiveCutsceneId);
	Payload->SetBoolField(TEXT("ducked"), bMusicDucked);
	Payload->SetNumberField(TEXT("at_sec"), AtSec);
	TraceLogger->LogEvent(TEXT("cutscene_music_duck_changed"), Payload);
	OnMusicDuckChanged.Broadcast(bMusicDucked);
}

bool UHalloramaCutsceneSubsystem::PlayCutscene(const FString& CutsceneId, FString& OutError)
{
	const FHalloramaCutsceneDefinition* Def = Cutscenes.Find(CutsceneId);
	if (!Def)
	{
		OutError = FString::Printf(TEXT("Unknown cutscene_id '%s'"), *CutsceneId);
		return false;
	}

	if (bIsPlaying)
	{
		StopCutscene(TEXT("interrupted"));
	}

	bIsPlaying = true;
	ActiveCutsceneId = CutsceneId;
	CursorSec = 0.0;
	bMusicDucked = false;
	FiredEvents.Empty();
	ActiveDialogueEndTimes.Empty();

	if (!TraceLogger.IsValid())
	{
		TraceLogger = FHalloramaTraceLogger::GetDefault();
	}

	if (UHalloramaDeadlineSubsystem* DL = ResolveDeadlineSubsystem())
	{
		DL->SetInCutscene(true);
	}

	TryStartMusicAudio(*Def);
	ApplyMusicEnvelopeGain();
	OnCutsceneStateChanged.Broadcast(CutsceneId, true, Def->DurationSec, Def->Music.bAutoDuck);

	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("cutscene_id"), CutsceneId);
		Payload->SetNumberField(TEXT("duration_sec"), Def->DurationSec);
		Payload->SetStringField(TEXT("music_track"), Def->Music.Track);
		Payload->SetNumberField(TEXT("fade_in_sec"), Def->Music.FadeInSec);
		Payload->SetBoolField(TEXT("auto_duck"), Def->Music.bAutoDuck);
		TraceLogger->LogEvent(TEXT("cutscene_started"), Payload);
	}

	// Dispatch events at exact 0.0s
	DispatchEventsInRange(0.0, true, 0.0);
	StartLivePlaybackTimer();
	return true;
}

void UHalloramaCutsceneSubsystem::DispatchEventsInRange(double RangeStart, bool bIncludeStart, double RangeEnd)
{
	const FHalloramaCutsceneDefinition* Def = Cutscenes.Find(ActiveCutsceneId);
	if (!Def)
	{
		return;
	}

	auto IsInRange = [RangeStart, bIncludeStart, RangeEnd](double T) -> bool
	{
		if (T > RangeEnd) return false;
		return bIncludeStart ? (T >= RangeStart) : (T > RangeStart);
	};

	TArray<FCutsceneScheduledEvent> Queue;

	for (int32 i = 0; i < Def->WorldVarTriggers.Num(); ++i)
	{
		const double T = Def->WorldVarTriggers[i].AtSec;
		const FString Key = FString::Printf(TEXT("trig_%d"), i);
		if (!FiredEvents.Contains(Key) && IsInRange(T))
		{
			Queue.Add({ T, ECutsceneEventKind::WorldVarTrigger, i, Key });
		}
	}

	for (int32 i = 0; i < Def->CameraCues.Num(); ++i)
	{
		const double T = Def->CameraCues[i].AtSec;
		const FString Key = FString::Printf(TEXT("cam_%d"), i);
		if (!FiredEvents.Contains(Key) && IsInRange(T))
		{
			Queue.Add({ T, ECutsceneEventKind::CameraCue, i, Key });
		}
	}

	for (int32 i = 0; i < Def->DialogueCues.Num(); ++i)
	{
		const FHalloramaDialogueCue& Cue = Def->DialogueCues[i];
		if (!Cue.FaceAnim.IsEmpty())
		{
			const double FaceT = FMath::Max(0.0, Cue.AtSec + Cue.FaceOffsetSec);
			const FString FaceKey = FString::Printf(TEXT("face_%d"), i);
			if (!FiredEvents.Contains(FaceKey) && IsInRange(FaceT))
			{
				Queue.Add({ FaceT, ECutsceneEventKind::FaceLayer, i, FaceKey });
			}
		}

		const FString StartKey = FString::Printf(TEXT("dlg_start_%d"), i);
		if (!FiredEvents.Contains(StartKey) && IsInRange(Cue.AtSec))
		{
			Queue.Add({ Cue.AtSec, ECutsceneEventKind::DialogueStart, i, StartKey });
		}

		const double EndT = Cue.AtSec + Cue.DurationSec;
		const FString EndKey = FString::Printf(TEXT("dlg_end_%d"), i);
		if (!FiredEvents.Contains(EndKey) && IsInRange(EndT))
		{
			Queue.Add({ EndT, ECutsceneEventKind::DialogueEnd, i, EndKey });
		}
	}

	// Strictly chronological sort (tie-break by Kind order so face fires before dialogue start)
	Queue.Sort([](const FCutsceneScheduledEvent& A, const FCutsceneScheduledEvent& B)
	{
		if (!FMath::IsNearlyEqual(A.Timestamp, B.Timestamp, 1e-6))
		{
			return A.Timestamp < B.Timestamp;
		}
		return static_cast<uint8>(A.Kind) < static_cast<uint8>(B.Kind);
	});

	for (const FCutsceneScheduledEvent& Ev : Queue)
	{
		FiredEvents.Add(Ev.EventKey);
		switch (Ev.Kind)
		{
		case ECutsceneEventKind::WorldVarTrigger:
		{
			const FHalloramaWorldVarTrigger& Trig = Def->WorldVarTriggers[Ev.Index];
			if (UHalloramaWorldStateSubsystem* WS = ResolveWorldState())
			{
				WS->SetVar(Trig.VarKey, Trig.SetValue, Trig.Reason.IsEmpty() ? FString::Printf(TEXT("cutscene_%s"), *ActiveCutsceneId) : Trig.Reason);
			}
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("cutscene_id"), ActiveCutsceneId);
			Payload->SetStringField(TEXT("var"), Trig.VarKey.ToString());
			Payload->SetNumberField(TEXT("set_value"), Trig.SetValue);
			Payload->SetNumberField(TEXT("at_sec"), Ev.Timestamp);
			TraceLogger->LogEvent(TEXT("cutscene_world_var_triggered"), Payload);
			break;
		}
		case ECutsceneEventKind::CameraCue:
		{
			const FHalloramaCameraCue& Cam = Def->CameraCues[Ev.Index];
			TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
			Payload->SetStringField(TEXT("cutscene_id"), ActiveCutsceneId);
			Payload->SetStringField(TEXT("cue_id"), Cam.CueId);
			Payload->SetStringField(TEXT("shot_type"), Cam.ShotType);
			Payload->SetNumberField(TEXT("at_sec"), Ev.Timestamp);
			TraceLogger->LogEvent(TEXT("cutscene_camera_cue"), Payload);
			break;
		}
		case ECutsceneEventKind::FaceLayer:
		{
			const FHalloramaDialogueCue& Cue = Def->DialogueCues[Ev.Index];
			FString SkipReason;
			if (!ShouldSkipDialogueCue(Cue, SkipReason))
			{
				TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
				Payload->SetStringField(TEXT("cutscene_id"), ActiveCutsceneId);
				Payload->SetStringField(TEXT("cue_id"), Cue.CueId);
				Payload->SetStringField(TEXT("speaker"), Cue.Speaker);
				Payload->SetStringField(TEXT("face_anim"), Cue.FaceAnim);
				Payload->SetNumberField(TEXT("at_sec"), Ev.Timestamp);
				TraceLogger->LogEvent(TEXT("cutscene_face_layer_triggered"), Payload);
				OnFaceLayerTriggered.Broadcast(Cue.Speaker, Cue.FaceAnim, Ev.Timestamp);
			}
			break;
		}
		case ECutsceneEventKind::DialogueStart:
		{
			const FHalloramaDialogueCue& Cue = Def->DialogueCues[Ev.Index];
			FString SkipReason;
			if (ShouldSkipDialogueCue(Cue, SkipReason))
			{
				TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
				Payload->SetStringField(TEXT("cutscene_id"), ActiveCutsceneId);
				Payload->SetStringField(TEXT("cue_id"), Cue.CueId);
				Payload->SetStringField(TEXT("speaker"), Cue.Speaker);
				Payload->SetBoolField(TEXT("skip_if_absent"), Cue.bSkipIfAbsent);
				Payload->SetStringField(TEXT("reason"), SkipReason);
				Payload->SetNumberField(TEXT("at_sec"), Ev.Timestamp);
				TraceLogger->LogEvent(TEXT("cutscene_dialogue_skipped"), Payload);
			}
			else
			{
				ActiveDialogueEndTimes.Add(Cue.CueId, Cue.AtSec + Cue.DurationSec);
				if (Def->Music.bAutoDuck)
				{
					SetMusicDucked(true, Ev.Timestamp);
				}
				TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
				Payload->SetStringField(TEXT("cutscene_id"), ActiveCutsceneId);
				Payload->SetStringField(TEXT("cue_id"), Cue.CueId);
				Payload->SetStringField(TEXT("speaker"), Cue.Speaker);
				Payload->SetStringField(TEXT("text"), Cue.Text);
				Payload->SetNumberField(TEXT("at_sec"), Ev.Timestamp);
				TraceLogger->LogEvent(TEXT("cutscene_dialogue_fired"), Payload);
				TryPlayDialogueAudio(Cue);
				OnDialogueCueFired.Broadcast(Cue.CueId, Cue.Speaker, Cue.Text);
			}
			break;
		}
		case ECutsceneEventKind::DialogueEnd:
		{
			const FHalloramaDialogueCue& Cue = Def->DialogueCues[Ev.Index];
			if (ActiveDialogueEndTimes.Remove(Cue.CueId) > 0)
			{
				OnDialogueCueEnded.Broadcast(Cue.CueId);
				if (Def->Music.bAutoDuck && ActiveDialogueEndTimes.Num() == 0)
				{
					SetMusicDucked(false, Ev.Timestamp);
				}
			}
			break;
		}
		}
	}
}

bool UHalloramaCutsceneSubsystem::AdvanceCutscene(double DeltaSec, FString& OutError)
{
	if (!bIsPlaying)
	{
		OutError = TEXT("No cutscene is currently playing");
		return false;
	}
	const FHalloramaCutsceneDefinition* Def = Cutscenes.Find(ActiveCutsceneId);
	if (!Def)
	{
		OutError = TEXT("Active cutscene definition missing");
		return false;
	}

	const double PrevCursor = CursorSec;
	const double NewCursor = FMath::Min(Def->DurationSec, CursorSec + FMath::Max(0.0, DeltaSec));
	CursorSec = NewCursor;

	DispatchEventsInRange(PrevCursor, false, NewCursor);
	ApplyMusicEnvelopeGain();

	if (CursorSec >= Def->DurationSec)
	{
		StopCutscene(TEXT("completed"));
	}
	return true;
}

bool UHalloramaCutsceneSubsystem::StopCutscene(const FString& Reason)
{
	if (!bIsPlaying)
	{
		return false;
	}

	ClearLivePlaybackTimer();

	const FHalloramaCutsceneDefinition* Def = Cutscenes.Find(ActiveCutsceneId);
	if (Def)
	{
		LastMusicEndBehavior = Def->Music.EndBehavior;
	}
	if (bMusicDucked)
	{
		SetMusicDucked(false, CursorSec);
	}
	FinalizeMusicAudio(LastMusicEndBehavior);

	if (!TraceLogger.IsValid())
	{
		TraceLogger = FHalloramaTraceLogger::GetDefault();
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("cutscene_id"), ActiveCutsceneId);
	Payload->SetStringField(TEXT("reason"), Reason);
	Payload->SetNumberField(TEXT("ended_at_sec"), CursorSec);
	Payload->SetStringField(TEXT("music_end_behavior"), LastMusicEndBehavior);
	Payload->SetNumberField(TEXT("fade_out_sec"), Def ? Def->Music.FadeOutSec : 0.0);
	TraceLogger->LogEvent(TEXT("cutscene_ended"), Payload);

	const FString EndedId = ActiveCutsceneId;
	bIsPlaying = false;
	ActiveDialogueEndTimes.Empty();
	OnCutsceneStateChanged.Broadcast(EndedId, false, Def ? Def->DurationSec : 0.0, Def ? Def->Music.bAutoDuck : false);

	if (UHalloramaDeadlineSubsystem* DL = ResolveDeadlineSubsystem())
	{
		DL->SetInCutscene(false);
	}
	return true;
}

bool UHalloramaCutsceneSubsystem::IsLiveGameplayWorld()
{
	return !IsRunningCommandlet() && !IsRunningDedicatedServer() && GEngine && GEngine->GameViewport != nullptr;
}

void UHalloramaCutsceneSubsystem::StartLivePlaybackTimer()
{
	if (!IsLiveGameplayWorld())
	{
		return;
	}
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().SetTimer(
			LiveAdvanceTimerHandle,
			this,
			&UHalloramaCutsceneSubsystem::HandleLiveAdvanceStep,
			0.05f,
			true
		);
	}
}

void UHalloramaCutsceneSubsystem::ClearLivePlaybackTimer()
{
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearTimer(LiveAdvanceTimerHandle);
	}
}

void UHalloramaCutsceneSubsystem::HandleLiveAdvanceStep()
{
	FString IgnoredErr;
	AdvanceCutscene(0.05, IgnoredErr);
}

FString UHalloramaCutsceneSubsystem::RepoAudioPathToUePath(const FString& RepoAudioPath)
{
	if (RepoAudioPath.IsEmpty())
	{
		return FString();
	}
	const FString BaseName = FPaths::GetBaseFilename(RepoAudioPath);
	return FString::Printf(TEXT("/Game/Audio/%s.%s"), *BaseName, *BaseName);
}

double UHalloramaCutsceneSubsystem::GetComputedMusicGain() const
{
	if (!bIsPlaying)
	{
		return LastMusicEndBehavior == TEXT("Carry_To_Gameplay") ? LastAppliedMusicGain : 0.0;
	}
	const FHalloramaCutsceneDefinition* Def = Cutscenes.Find(ActiveCutsceneId);
	if (!Def)
	{
		return 0.0;
	}
	const double BaseVol = FMath::Clamp(Def->Music.Volume, 0.0, 1.0);
	double Envelope = 1.0;
	if (Def->Music.FadeInSec > 0.0 && CursorSec < Def->Music.FadeInSec)
	{
		Envelope = FMath::Min(Envelope, FMath::Clamp(CursorSec / Def->Music.FadeInSec, 0.0, 1.0));
	}
	if (Def->Music.FadeOutSec > 0.0 && CursorSec > (Def->DurationSec - Def->Music.FadeOutSec))
	{
		const double Remaining = FMath::Max(0.0, Def->DurationSec - CursorSec);
		Envelope = FMath::Min(Envelope, FMath::Clamp(Remaining / Def->Music.FadeOutSec, 0.0, 1.0));
	}
	const double DuckMult = (Def->Music.bAutoDuck && bMusicDucked) ? 0.35 : 1.0;
	return BaseVol * Envelope * DuckMult;
}

void UHalloramaCutsceneSubsystem::ApplyMusicEnvelopeGain()
{
	LastAppliedMusicGain = GetComputedMusicGain();
	if (MusicAudioComponent && MusicAudioComponent->IsPlaying())
	{
		MusicAudioComponent->SetVolumeMultiplier(static_cast<float>(LastAppliedMusicGain));
	}
}

void UHalloramaCutsceneSubsystem::TryStartMusicAudio(const FHalloramaCutsceneDefinition& Def)
{
	if (!IsLiveGameplayWorld())
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const FString UePath = RepoAudioPathToUePath(Def.Music.Track);
	if (UePath.IsEmpty())
	{
		return;
	}
	USoundBase* Sound = LoadObject<USoundBase>(nullptr, *UePath, nullptr, LOAD_Quiet | LOAD_NoWarn);
	if (!Sound)
	{
		return;
	}
	MusicAudioComponent = UGameplayStatics::SpawnSound2D(World, Sound, static_cast<float>(GetComputedMusicGain()), 1.0f, 0.0f, nullptr, false, false);
}

void UHalloramaCutsceneSubsystem::TryPlayDialogueAudio(const FHalloramaDialogueCue& Cue)
{
	if (!IsLiveGameplayWorld() || Cue.AudioRef.IsEmpty())
	{
		return;
	}
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}
	const FString UePath = RepoAudioPathToUePath(Cue.AudioRef);
	USoundBase* Sound = LoadObject<USoundBase>(nullptr, *UePath, nullptr, LOAD_Quiet | LOAD_NoWarn);
	if (!Sound)
	{
		return;
	}
	DialogueAudioComponent = UGameplayStatics::SpawnSound2D(World, Sound, 1.0f, 1.0f, 0.0f, nullptr, false, false);
}

void UHalloramaCutsceneSubsystem::FinalizeMusicAudio(const FString& EndBehavior)
{
	if (EndBehavior == TEXT("Carry_To_Gameplay"))
	{
		return;
	}
	LastAppliedMusicGain = 0.0;
	if (MusicAudioComponent)
	{
		if (EndBehavior == TEXT("Fade_Out"))
		{
			MusicAudioComponent->FadeOut(0.5f, 0.0f);
		}
		else
		{
			MusicAudioComponent->Stop();
		}
		MusicAudioComponent = nullptr;
	}
}
