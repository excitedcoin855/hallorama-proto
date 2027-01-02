#include "HalloramaAnimSequenceSubsystem.h"
#include "HalloramaSignalBusSubsystem.h"
#include "HalloramaTypes.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaProtoModule.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

void UHalloramaAnimSequenceSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHalloramaSignalBusSubsystem>();
	TraceLogger = FHalloramaTraceLogger::GetDefault();
	FString Err;
	if (!LoadSequencesFromDir(HalloramaRepoPaths::GetAnimSequencesDir(), Err))
	{
		UE_LOG(LogHallorama, Warning, TEXT("AnimSequence load warning: %s"), *Err);
	}
}

void UHalloramaAnimSequenceSubsystem::Deinitialize()
{
	ActiveStates.Empty();
	OnAnimNotifyFired.Clear();
	Super::Deinitialize();
}

void UHalloramaAnimSequenceSubsystem::SetDependenciesForTest(UHalloramaSignalBusSubsystem* InSB, TSharedPtr<FHalloramaTraceLogger> InLogger)
{
	SignalBusOverride = InSB;
	TraceLogger = InLogger.IsValid() ? InLogger : FHalloramaTraceLogger::GetDefault();
}

UHalloramaSignalBusSubsystem* UHalloramaAnimSequenceSubsystem::ResolveSignalBus() const
{
	if (UHalloramaSignalBusSubsystem* O = SignalBusOverride.Get()) return O;
	if (UGameInstance* GI = GetGameInstance()) return GI->GetSubsystem<UHalloramaSignalBusSubsystem>();
	return nullptr;
}

bool UHalloramaAnimSequenceSubsystem::LoadSequencesFromDir(const FString& AnimDir, FString& OutError)
{
	Sequences.Empty();
	if (!IFileManager::Get().DirectoryExists(*AnimDir))
	{
		return true;
	}
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *FPaths::Combine(AnimDir, TEXT("*.json")), true, false);
	Files.Sort();

	for (const FString& FileName : Files)
	{
		const FString FullPath = FPaths::Combine(AnimDir, FileName);
		FString Raw;
		if (!FFileHelper::LoadFileToString(Raw, *FullPath))
		{
			OutError = FString::Printf(TEXT("Failed reading anim sequence: %s"), *FullPath);
			return false;
		}
		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("Invalid JSON in anim sequence: %s"), *FullPath);
			return false;
		}

		FHalloramaAnimSequenceDef Def;
		Def.AnimSeqId = Root->GetStringField(TEXT("anim_seq_id"));
		Root->TryGetStringField(TEXT("rig_profile"), Def.RigProfile);
		Root->TryGetStringField(TEXT("asset_ref"), Def.AssetRef);
		Root->TryGetNumberField(TEXT("duration_sec"), Def.DurationSec);
		Root->TryGetBoolField(TEXT("root_motion"), Def.bRootMotion);

		const TArray<TSharedPtr<FJsonValue>>* TagsPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("locomotion_tags"), TagsPtr) && TagsPtr)
		{
			for (const TSharedPtr<FJsonValue>& Val : *TagsPtr)
			{
				if (Val.IsValid() && Val->Type == EJson::String) Def.LocomotionTags.Add(FName(*Val->AsString()));
			}
		}

		auto ParseClipObj = [](const TSharedPtr<FJsonObject>& Obj, const FString& FallbackId) -> FHalloramaAnimClipDef
		{
			FHalloramaAnimClipDef Clip;
			Clip.ClipId = Obj->HasField(TEXT("clip_id")) ? Obj->GetStringField(TEXT("clip_id")) : FallbackId;
			Obj->TryGetStringField(TEXT("asset_ref"), Clip.AssetRef);
			Obj->TryGetNumberField(TEXT("duration_sec"), Clip.DurationSec);
			Obj->TryGetNumberField(TEXT("blend_in_sec"), Clip.BlendInSec);
			Obj->TryGetNumberField(TEXT("blend_out_sec"), Clip.BlendOutSec);
			Obj->TryGetNumberField(TEXT("cancel_window_sec"), Clip.CancelWindowSec);
			return Clip;
		};

		const TArray<TSharedPtr<FJsonValue>>* ClipsPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("clips"), ClipsPtr) && ClipsPtr)
		{
			for (const TSharedPtr<FJsonValue>& Val : *ClipsPtr)
			{
				if (Val.IsValid() && Val->Type == EJson::Object) Def.Clips.Add(ParseClipObj(Val->AsObject(), TEXT("clip")));
			}
		}
		const TSharedPtr<FJsonObject>* CompPtr = nullptr;
		if (Root->TryGetObjectField(TEXT("composite_clips"), CompPtr) && CompPtr)
		{
			static const TCHAR* SlotNames[4] = { TEXT("alpha"), TEXT("beta"), TEXT("gamma"), TEXT("delta") };
			for (const TCHAR* Slot : SlotNames)
			{
				const TSharedPtr<FJsonObject>* SlotObj = nullptr;
				if ((*CompPtr)->TryGetObjectField(Slot, SlotObj) && SlotObj)
				{
					Def.Clips.Add(ParseClipObj(*SlotObj, Slot));
				}
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* NotifiesPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("notifies"), NotifiesPtr) && NotifiesPtr)
		{
			for (const TSharedPtr<FJsonValue>& Val : *NotifiesPtr)
			{
				if (!Val.IsValid() || Val->Type != EJson::Object) continue;
				const TSharedPtr<FJsonObject> NObj = Val->AsObject();
				FHalloramaAnimNotifyDef N;
				NObj->TryGetNumberField(TEXT("at_sec"), N.AtSec);
				NObj->TryGetStringField(TEXT("notify_type"), N.NotifyType);
				NObj->TryGetStringField(TEXT("emit_signal"), N.EmitSignal);
				NObj->TryGetStringField(TEXT("audio_ref"), N.AudioRef);
				NObj->TryGetStringField(TEXT("vfx_cue"), N.VfxCue);
				Def.Notifies.Add(N);
			}
		}

		Sequences.Add(Def.AnimSeqId, Def);
	}
	return true;
}

bool UHalloramaAnimSequenceSubsystem::PlaySequence(FName OwnerKey, const FString& AnimSeqId, FString& OutError)
{
	const FHalloramaAnimSequenceDef* Def = Sequences.Find(AnimSeqId);
	if (!Def)
	{
		OutError = FString::Printf(TEXT("Unknown anim_seq_id: %s"), *AnimSeqId);
		return false;
	}
	FHalloramaActiveAnimState State;
	State.AnimSeqId = AnimSeqId;
	State.CursorSec = 0.0;
	UpdateCancelWindow(*Def, State);
	ActiveStates.Add(OwnerKey, State);
	return true;
}

void UHalloramaAnimSequenceSubsystem::UpdateCancelWindow(const FHalloramaAnimSequenceDef& Def, FHalloramaActiveAnimState& State)
{
	double Elapsed = 0.0;
	bool bOpen = false;
	for (const FHalloramaAnimClipDef& Clip : Def.Clips)
	{
		const double ClipEnd = Elapsed + Clip.DurationSec;
		if (State.CursorSec >= Elapsed && State.CursorSec <= ClipEnd)
		{
			if (Clip.CancelWindowSec > 0.0 && (State.CursorSec - Elapsed) >= (Clip.DurationSec - Clip.CancelWindowSec))
			{
				bOpen = true;
			}
			break;
		}
		Elapsed = ClipEnd;
	}
	State.bCancelWindowOpen = bOpen;
}

bool UHalloramaAnimSequenceSubsystem::AdvanceSequence(FName OwnerKey, double DeltaSec)
{
	FHalloramaActiveAnimState* State = ActiveStates.Find(OwnerKey);
	if (!State || DeltaSec < 0.0)
	{
		return false;
	}
	const FHalloramaAnimSequenceDef* Def = Sequences.Find(State->AnimSeqId);
	if (!Def)
	{
		ActiveStates.Remove(OwnerKey);
		return false;
	}

	const double Prev = State->CursorSec;
	State->CursorSec = FMath::Min(Def->DurationSec, Prev + DeltaSec);
	UpdateCancelWindow(*Def, *State);

	for (int32 i = 0; i < Def->Notifies.Num(); ++i)
	{
		if (State->FiredNotifyIndices.Contains(i)) continue;
		const FHalloramaAnimNotifyDef& N = Def->Notifies[i];
		if (N.AtSec >= 0.0 && N.AtSec <= State->CursorSec)
		{
			State->FiredNotifyIndices.Add(i);
			FString Payload = N.EmitSignal;
			if (N.NotifyType == TEXT("signal") && !N.EmitSignal.IsEmpty())
			{
				if (UHalloramaSignalBusSubsystem* SB = ResolveSignalBus())
				{
					SB->EmitSignal(N.EmitSignal, OwnerKey.ToString());
				}
			}
			else if (N.NotifyType == TEXT("audio"))
			{
				Payload = N.AudioRef;
			}
			else if (N.NotifyType == TEXT("vfx"))
			{
				Payload = N.VfxCue;
			}
			else if (N.NotifyType == TEXT("window_open"))
			{
				State->bCancelWindowOpen = true;
			}
			else if (N.NotifyType == TEXT("window_close"))
			{
				State->bCancelWindowOpen = false;
			}
			OnAnimNotifyFired.Broadcast(Def->AnimSeqId, N.NotifyType, Payload);

			if (TraceLogger.IsValid())
			{
				TSharedPtr<FJsonObject> TraceObj = MakeShared<FJsonObject>();
				TraceObj->SetStringField(TEXT("anim_seq_id"), Def->AnimSeqId);
				TraceObj->SetStringField(TEXT("notify_type"), N.NotifyType);
				TraceObj->SetStringField(TEXT("payload"), Payload);
				TraceLogger->LogEvent(TEXT("anim_notify_fired"), TraceObj);
			}
		}
	}

	if (State->CursorSec >= Def->DurationSec)
	{
		ActiveStates.Remove(OwnerKey);
	}
	return true;
}

void UHalloramaAnimSequenceSubsystem::StopSequence(FName OwnerKey)
{
	ActiveStates.Remove(OwnerKey);
}

bool UHalloramaAnimSequenceSubsystem::IsInCancelWindow(FName OwnerKey) const
{
	const FHalloramaActiveAnimState* State = ActiveStates.Find(OwnerKey);
	return State ? State->bCancelWindowOpen : false;
}

TArray<FName> UHalloramaAnimSequenceSubsystem::GetLocomotionTags(const FString& AnimSeqId) const
{
	const FHalloramaAnimSequenceDef* Def = Sequences.Find(AnimSeqId);
	return Def ? Def->LocomotionTags : TArray<FName>();
}

double UHalloramaAnimSequenceSubsystem::GetCursorSec(FName OwnerKey) const
{
	const FHalloramaActiveAnimState* State = ActiveStates.Find(OwnerKey);
	return State ? State->CursorSec : 0.0;
}
