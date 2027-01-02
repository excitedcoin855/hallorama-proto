#include "HalloramaSaveSubsystem.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "HalloramaSkyWarpSubsystem.h"
#include "HalloramaDeadlineSubsystem.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaProtoModule.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Policies/PrettyJsonPrintPolicy.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"

#if PLATFORM_WINDOWS
#include "Windows/AllowWindowsPlatformTypes.h"
#include <windows.h>
#include "Windows/HideWindowsPlatformTypes.h"
#endif

void UHalloramaSaveSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UHalloramaWorldStateSubsystem>();
	SaveRootDir = HalloramaRepoPaths::GetDefaultSaveDir();
	TraceLogger = FHalloramaTraceLogger::GetDefault();
	LoadRingCursorIfPresent();
}

void UHalloramaSaveSubsystem::SetSaveRootDir(const FString& InSaveRootDir)
{
	SaveRootDir = FPaths::ConvertRelativePathToFull(InSaveRootDir);
	LoadRingCursorIfPresent();
}

void UHalloramaSaveSubsystem::ResetSessionState(bool bClearLastSaveId)
{
	NextRingSlot = 0;
	SaveSequence = 0;
	if (bClearLastSaveId)
	{
		LastSaveId.Empty();
	}
}

void UHalloramaSaveSubsystem::SetWorldStateOverride(UHalloramaWorldStateSubsystem* InWorldState)
{
	WorldStateOverride = InWorldState;
}

void UHalloramaSaveSubsystem::SetFogController(UHalloramaFogControllerComponent* InFogController)
{
	FogControllerPtr = InFogController;
}

void UHalloramaSaveSubsystem::SetSkyWarpSubsystem(UHalloramaSkyWarpSubsystem* InSkyWarp)
{
	SkyWarpPtr = InSkyWarp;
}

void UHalloramaSaveSubsystem::SetDeadlineSubsystem(UHalloramaDeadlineSubsystem* InDeadline)
{
	DeadlinePtr = InDeadline;
}

UHalloramaDeadlineSubsystem* UHalloramaSaveSubsystem::ResolveDeadlineSubsystem() const
{
	if (UHalloramaDeadlineSubsystem* Override = DeadlinePtr.Get())
	{
		return Override;
	}
	if (UGameInstance* GI = GetGameInstance())
	{
		return GI->GetSubsystem<UHalloramaDeadlineSubsystem>();
	}
	return nullptr;
}

void UHalloramaSaveSubsystem::SetTraceLogger(TSharedPtr<FHalloramaTraceLogger> InLogger)
{
	TraceLogger = InLogger.IsValid() ? InLogger : FHalloramaTraceLogger::GetDefault();
}

void UHalloramaSaveSubsystem::SetCurrentDistrictId(const FString& DistrictId)
{
	CurrentDistrictId = DistrictId;
	if (UHalloramaFogControllerComponent* FC = FogControllerPtr.Get())
	{
		FString IgnoredErr;
		FC->SetDistrict(DistrictId, IgnoredErr);
	}
}

void UHalloramaSaveSubsystem::SetCurrentFogMood(EHalloramaFogMood Mood)
{
	FallbackFogMood = Mood;
	if (UHalloramaFogControllerComponent* FC = FogControllerPtr.Get())
	{
		FC->SetManualFogMood(Mood);
	}
}

EHalloramaFogMood UHalloramaSaveSubsystem::GetCurrentFogMood() const
{
	if (const UHalloramaFogControllerComponent* FC = FogControllerPtr.Get())
	{
		return FC->GetEffectiveFogMood();
	}
	return FallbackFogMood;
}

void UHalloramaSaveSubsystem::SetActiveTimer(const FString& DeadlineId, double RemainingSec, bool bPaused)
{
	const double ClampedSec = FMath::Max(0.0, RemainingSec);
	for (FHalloramaActiveTimer& Timer : ActiveTimers)
	{
		if (Timer.DeadlineId == DeadlineId)
		{
			Timer.RemainingSec = ClampedSec;
			Timer.bPaused = bPaused;
			return;
		}
	}
	FHalloramaActiveTimer NewTimer;
	NewTimer.DeadlineId = DeadlineId;
	NewTimer.RemainingSec = ClampedSec;
	NewTimer.bPaused = bPaused;
	ActiveTimers.Add(NewTimer);
}

void UHalloramaSaveSubsystem::ClearActiveTimers()
{
	ActiveTimers.Empty();
}

FString UHalloramaSaveSubsystem::GetQuickRingPath(int32 SlotIndex) const
{
	return FPaths::Combine(SaveRootDir, FString::Printf(TEXT("quick_ring_%d.json"), SlotIndex));
}

FString UHalloramaSaveSubsystem::GetDecisionAnchorPath(const FString& AnchorId) const
{
	return FPaths::Combine(SaveRootDir, TEXT("anchors"), FString::Printf(TEXT("%s.json"), *AnchorId));
}

FString UHalloramaSaveSubsystem::GetRingCursorPath() const
{
	return FPaths::Combine(SaveRootDir, TEXT("ring_cursor.json"));
}

UHalloramaWorldStateSubsystem* UHalloramaSaveSubsystem::ResolveWorldState() const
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

FString UHalloramaSaveSubsystem::GenerateSaveId(const FString& Prefix)
{
	++SaveSequence;
	return FString::Printf(TEXT("%s_%s_%03d"), *Prefix, *HalloramaStringUtil::GetUtcCompact(), SaveSequence);
}

bool UHalloramaSaveSubsystem::SaveQuickRing(
	FString& OutSavePath,
	FHalloramaSaveMetadata& OutMeta,
	FString& OutError,
	const FVector& Location,
	const FRotator& Rotation
)
{
	UHalloramaWorldStateSubsystem* WS = ResolveWorldState();
	if (!WS)
	{
		OutError = TEXT("WorldStateSubsystem unavailable");
		return false;
	}

	const int32 Slot = FMath::Clamp(NextRingSlot, 0, RingSlotCount - 1);
	FString EffectiveDistrict = CurrentDistrictId;
	FVector EffectiveLocation = Location;
	FRotator EffectiveRotation = Rotation;

	// Mid-warp quicksave clamping: never reject — clamp to pre-warp district/transform and log.
	bool bClampedMidWarp = false;
	UHalloramaSkyWarpSubsystem* SkyWarp = SkyWarpPtr.Get();
	if (!SkyWarp)
	{
		if (UGameInstance* GI = GetGameInstance())
		{
			SkyWarp = GI->GetSubsystem<UHalloramaSkyWarpSubsystem>();
		}
	}
	if (SkyWarp && SkyWarp->IsWarping())
	{
		bClampedMidWarp = true;
		EffectiveDistrict = SkyWarp->GetPreWarpDistrictId();
		EffectiveLocation = SkyWarp->GetPreWarpLocation();
		EffectiveRotation = SkyWarp->GetPreWarpRotation();
		if (!TraceLogger.IsValid())
		{
			TraceLogger = FHalloramaTraceLogger::GetDefault();
		}
		TSharedPtr<FJsonObject> ClampPayload = MakeShared<FJsonObject>();
		ClampPayload->SetStringField(TEXT("clamped_district_id"), EffectiveDistrict);
		ClampPayload->SetStringField(TEXT("target_district_id"), SkyWarp->GetTargetDistrictId());
		ClampPayload->SetNumberField(TEXT("slot_index"), Slot);
		TraceLogger->LogEvent(TEXT("save_clamped_mid_warp"), ClampPayload);
	}

	FHalloramaSaveMetadata Meta;
	Meta.SaveId = GenerateSaveId(FString::Printf(TEXT("qs_ring_%d"), Slot));
	Meta.SaveType = TEXT("quick_ring");
	Meta.SlotIndex = Slot;
	Meta.ParentSaveId = LastSaveId;
	Meta.FogMood = GetCurrentFogMood();
	Meta.DistrictId = EffectiveDistrict;
	Meta.TimestampUtc = HalloramaStringUtil::GetUtcIso8601();
	Meta.Location = EffectiveLocation;
	Meta.Rotation = EffectiveRotation;
	if (UHalloramaDeadlineSubsystem* DL = ResolveDeadlineSubsystem())
	{
		TArray<FHalloramaActiveTimer> LiveTimers = DL->ExportActiveTimersForSave();
		Meta.ActiveTimers = LiveTimers.Num() > 0 ? LiveTimers : ActiveTimers;
	}
	else
	{
		Meta.ActiveTimers = ActiveTimers;
	}
	Meta.DeltaWorldState = WS->ExportDeltaState();
	Meta.DynamicGameplayTagNames = WS->GetGameplayTagNames();
	Meta.GameplayTags = WS->GetGameplayTags();

	const FString TargetPath = GetQuickRingPath(Slot);
	if (!WriteSaveAtomically(TargetPath, Meta, OutError))
	{
		return false;
	}

	LastSaveId = Meta.SaveId;
	NextRingSlot = (Slot + 1) % RingSlotCount;
	WriteRingCursorAtomically(OutError);

	OutSavePath = TargetPath;
	OutMeta = Meta;
	const FString ToastMsg = bClampedMidWarp
		? FString::Printf(TEXT("Mid-Warp Clamped -> %s [Slot %d]"), *EffectiveDistrict, Slot)
		: FString::Printf(TEXT("Quicksaved [Slot %d]"), Slot);
	OnSaveEvent.Broadcast(bClampedMidWarp ? TEXT("quick_ring_clamped") : TEXT("quick_ring_save"), Slot, bClampedMidWarp, ToastMsg);
	return true;
}

bool UHalloramaSaveSubsystem::LoadQuickRing(
	int32 SlotIndex,
	FHalloramaSaveMetadata& OutMeta,
	FString& OutError
)
{
	if (SlotIndex < 0 || SlotIndex >= RingSlotCount)
	{
		OutError = FString::Printf(TEXT("Ring slot_index %d out of range [0..%d]"), SlotIndex, RingSlotCount - 1);
		return false;
	}
	return ReadAndApplySave(GetQuickRingPath(SlotIndex), OutMeta, OutError);
}

bool UHalloramaSaveSubsystem::SaveDecisionAnchor(
	const FString& AnchorId,
	const FString& AnchorLabel,
	FString& OutSavePath,
	FHalloramaSaveMetadata& OutMeta,
	FString& OutError,
	const FVector& Location,
	const FRotator& Rotation
)
{
	if (AnchorId.TrimStartAndEnd().IsEmpty())
	{
		OutError = TEXT("anchor_id must be non-empty");
		return false;
	}

	const FString TargetPath = GetDecisionAnchorPath(AnchorId);
	if (IFileManager::Get().FileExists(*TargetPath))
	{
		OutError = FString::Printf(TEXT("Decision Anchor '%s' already exists and is immutable"), *AnchorId);
		return false;
	}

	UHalloramaWorldStateSubsystem* WS = ResolveWorldState();
	if (!WS)
	{
		OutError = TEXT("WorldStateSubsystem unavailable");
		return false;
	}

	FHalloramaSaveMetadata Meta;
	Meta.SaveId = AnchorId;
	Meta.SaveType = TEXT("decision_anchor");
	Meta.AnchorId = AnchorId;
	Meta.AnchorLabel = AnchorLabel;
	Meta.ParentSaveId = LastSaveId;
	Meta.FogMood = GetCurrentFogMood();
	Meta.DistrictId = CurrentDistrictId;
	Meta.TimestampUtc = HalloramaStringUtil::GetUtcIso8601();
	Meta.Location = Location;
	Meta.Rotation = Rotation;
	if (UHalloramaDeadlineSubsystem* DL = ResolveDeadlineSubsystem())
	{
		TArray<FHalloramaActiveTimer> LiveTimers = DL->ExportActiveTimersForSave();
		Meta.ActiveTimers = LiveTimers.Num() > 0 ? LiveTimers : ActiveTimers;
	}
	else
	{
		Meta.ActiveTimers = ActiveTimers;
	}
	Meta.DeltaWorldState = WS->ExportDeltaState();
	Meta.DynamicGameplayTagNames = WS->GetGameplayTagNames();
	Meta.GameplayTags = WS->GetGameplayTags();

	if (!WriteSaveAtomically(TargetPath, Meta, OutError))
	{
		return false;
	}

	LastSaveId = Meta.SaveId;
	WriteRingCursorAtomically(OutError);

	OutSavePath = TargetPath;
	OutMeta = Meta;
	OnSaveEvent.Broadcast(TEXT("decision_anchor_save"), INDEX_NONE, false, FString::Printf(TEXT("Decision Anchor: %s"), *AnchorId));
	return true;
}

bool UHalloramaSaveSubsystem::LoadDecisionAnchor(
	const FString& AnchorId,
	FHalloramaSaveMetadata& OutMeta,
	FString& OutError
)
{
	return ReadAndApplySave(GetDecisionAnchorPath(AnchorId), OutMeta, OutError);
}

bool UHalloramaSaveSubsystem::WriteSaveAtomically(
	const FString& TargetPath,
	const FHalloramaSaveMetadata& Meta,
	FString& OutError
)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetStringField(TEXT("schema_type"), TEXT("quicksave"));
	Root->SetStringField(TEXT("schema_version"), TEXT("1.0.0"));
	Root->SetStringField(TEXT("save_id"), Meta.SaveId);
	Root->SetStringField(TEXT("save_type"), Meta.SaveType);

	if (Meta.ParentSaveId.IsEmpty())
	{
		Root->SetField(TEXT("parent_save_id"), MakeShared<FJsonValueNull>());
	}
	else
	{
		Root->SetStringField(TEXT("parent_save_id"), Meta.ParentSaveId);
	}

	Root->SetStringField(TEXT("fog_mood"), HalloramaStringUtil::FogMoodToString(Meta.FogMood));

	if (Meta.SaveType == TEXT("quick_ring"))
	{
		Root->SetNumberField(TEXT("slot_index"), Meta.SlotIndex);
	}
	else if (Meta.SaveType == TEXT("decision_anchor"))
	{
		Root->SetStringField(TEXT("anchor_id"), Meta.AnchorId);
		if (!Meta.AnchorLabel.IsEmpty())
		{
			Root->SetStringField(TEXT("anchor_label"), Meta.AnchorLabel);
		}
	}

	Root->SetStringField(TEXT("timestamp_utc"), Meta.TimestampUtc);
	Root->SetStringField(TEXT("district_id"), Meta.DistrictId);

	TSharedRef<FJsonObject> TransformObj = MakeShared<FJsonObject>();
	TArray<TSharedPtr<FJsonValue>> LocArr = {
		MakeShared<FJsonValueNumber>(Meta.Location.X),
		MakeShared<FJsonValueNumber>(Meta.Location.Y),
		MakeShared<FJsonValueNumber>(Meta.Location.Z)
	};
	TArray<TSharedPtr<FJsonValue>> RotArr = {
		MakeShared<FJsonValueNumber>(Meta.Rotation.Pitch),
		MakeShared<FJsonValueNumber>(Meta.Rotation.Yaw),
		MakeShared<FJsonValueNumber>(Meta.Rotation.Roll)
	};
	TransformObj->SetArrayField(TEXT("location"), LocArr);
	TransformObj->SetArrayField(TEXT("rotation"), RotArr);
	Root->SetObjectField(TEXT("player_transform"), TransformObj);

	TArray<TSharedPtr<FJsonValue>> TimerArr;
	for (const FHalloramaActiveTimer& Timer : Meta.ActiveTimers)
	{
		TSharedRef<FJsonObject> TObj = MakeShared<FJsonObject>();
		TObj->SetStringField(TEXT("deadline_id"), Timer.DeadlineId);
		TObj->SetNumberField(TEXT("remaining_sec"), Timer.RemainingSec);
		TObj->SetBoolField(TEXT("paused"), Timer.bPaused);
		TimerArr.Add(MakeShared<FJsonValueObject>(TObj));
	}
	Root->SetArrayField(TEXT("active_timers"), TimerArr);

	// Strictly delta-only: never emit 0 values (SCHEMA.json uint8_nonzero).
	TSharedRef<FJsonObject> WsObj = MakeShared<FJsonObject>();
	TArray<FName> SortedKeys;
	Meta.DeltaWorldState.GetKeys(SortedKeys);
	SortedKeys.Sort(FNameLexicalLess());
	for (const FName& Key : SortedKeys)
	{
		const uint8 Val = Meta.DeltaWorldState[Key];
		if (Val != 0)
		{
			WsObj->SetNumberField(Key.ToString(), Val);
		}
	}
	Root->SetObjectField(TEXT("world_state"), WsObj);
	if (Meta.DynamicGameplayTagNames.Num() > 0)
	{
		TArray<FName> SortedTags = Meta.DynamicGameplayTagNames.Array();
		SortedTags.Sort(FNameLexicalLess());
		TArray<TSharedPtr<FJsonValue>> TagArr;
		for (const FName& TName : SortedTags)
		{
			TagArr.Add(MakeShared<FJsonValueString>(TName.ToString()));
		}
		Root->SetArrayField(TEXT("gameplay_tags"), TagArr);
	}
	Root->SetStringField(TEXT("write_mode"), TEXT("atomic_tmp"));

	FString JsonText;
	TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&JsonText);
	if (!FJsonSerializer::Serialize(Root, Writer))
	{
		OutError = TEXT("JSON serialization failed");
		return false;
	}

	if (!ValidateSerializedSaveJson(JsonText, OutError))
	{
		return false;
	}

	if (!AtomicWriteStringToFile(TargetPath, JsonText, OutError))
	{
		return false;
	}

	if (TraceLogger.IsValid())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("save_id"), Meta.SaveId);
		Payload->SetStringField(TEXT("save_type"), Meta.SaveType);
		if (Meta.ParentSaveId.IsEmpty())
		{
			Payload->SetField(TEXT("parent_save_id"), MakeShared<FJsonValueNull>());
		}
		else
		{
			Payload->SetStringField(TEXT("parent_save_id"), Meta.ParentSaveId);
		}
		if (Meta.SaveType == TEXT("quick_ring"))
		{
			Payload->SetNumberField(TEXT("slot_index"), Meta.SlotIndex);
		}
		else
		{
			Payload->SetStringField(TEXT("anchor_id"), Meta.AnchorId);
		}
		Payload->SetStringField(TEXT("fog_mood"), HalloramaStringUtil::FogMoodToString(Meta.FogMood));
		Payload->SetNumberField(TEXT("delta_count"), Meta.DeltaWorldState.Num());
		Payload->SetStringField(TEXT("path"), TargetPath);
		TraceLogger->LogEvent(TEXT("save_written"), Payload);
	}

	return true;
}

bool UHalloramaSaveSubsystem::WriteRingCursorAtomically(FString& OutError)
{
	TSharedRef<FJsonObject> Root = MakeShared<FJsonObject>();
	Root->SetNumberField(TEXT("next_slot"), NextRingSlot);
	if (LastSaveId.IsEmpty())
	{
		Root->SetField(TEXT("last_save_id"), MakeShared<FJsonValueNull>());
	}
	else
	{
		Root->SetStringField(TEXT("last_save_id"), LastSaveId);
	}

	FString JsonText;
	TSharedRef<TJsonWriter<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>> Writer =
		TJsonWriterFactory<TCHAR, TPrettyJsonPrintPolicy<TCHAR>>::Create(&JsonText);
	if (!FJsonSerializer::Serialize(Root, Writer))
	{
		OutError = TEXT("Failed to serialize ring_cursor.json");
		return false;
	}
	return AtomicWriteStringToFile(GetRingCursorPath(), JsonText, OutError);
}

bool UHalloramaSaveSubsystem::LoadRingCursorIfPresent()
{
	const FString CursorPath = GetRingCursorPath();
	if (!IFileManager::Get().FileExists(*CursorPath))
	{
		return false;
	}

	FString Raw;
	if (!FFileHelper::LoadFileToString(Raw, *CursorPath))
	{
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		return false;
	}

	double SlotNum = 0.0;
	if (Root->TryGetNumberField(TEXT("next_slot"), SlotNum))
	{
		NextRingSlot = FMath::Clamp(FMath::RoundToInt(SlotNum), 0, RingSlotCount - 1);
	}

	FString LoadedLastId;
	if (Root->TryGetStringField(TEXT("last_save_id"), LoadedLastId))
	{
		LastSaveId = LoadedLastId;
	}
	else
	{
		LastSaveId.Empty();
	}
	return true;
}

bool UHalloramaSaveSubsystem::ValidateSerializedSaveJson(const FString& JsonText, FString& OutError)
{
	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(JsonText);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = TEXT("Self-validation failed: serialized JSON could not be re-parsed");
		return false;
	}

	if (Root->GetStringField(TEXT("schema_type")) != TEXT("quicksave") ||
		Root->GetStringField(TEXT("write_mode")) != TEXT("atomic_tmp"))
	{
		OutError = TEXT("Self-validation failed: invalid schema_type or write_mode");
		return false;
	}

	const TSharedPtr<FJsonObject>* WsPtr = nullptr;
	if (!Root->TryGetObjectField(TEXT("world_state"), WsPtr) || !WsPtr)
	{
		OutError = TEXT("Self-validation failed: missing world_state object");
		return false;
	}

	for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*WsPtr)->Values)
	{
		const int32 Val = FMath::RoundToInt(Pair.Value->AsNumber());
		if (Val < 1 || Val > 255)
		{
			OutError = FString::Printf(TEXT("Self-validation failed: delta world_state['%s']=%d violates uint8_nonzero (1..255)"), *Pair.Key, Val);
			return false;
		}
	}

	return true;
}

bool UHalloramaSaveSubsystem::AtomicWriteStringToFile(
	const FString& TargetPath,
	const FString& Content,
	FString& OutError
)
{
	const FString Dir = FPaths::GetPath(TargetPath);
	if (!IFileManager::Get().MakeDirectory(*Dir, true))
	{
		OutError = FString::Printf(TEXT("Failed to create save directory: %s"), *Dir);
		return false;
	}

	const FString TmpPath = FPaths::Combine(Dir, TEXT("save.tmp"));
	if (!FFileHelper::SaveStringToFile(
			Content,
			*TmpPath,
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,
			&IFileManager::Get(),
			FILEWRITE_None
		))
	{
		OutError = FString::Printf(TEXT("Failed writing temp save file: %s"), *TmpPath);
		return false;
	}

#if PLATFORM_WINDOWS
	const FString WinTmp = FPaths::ConvertRelativePathToFull(TmpPath).Replace(TEXT("/"), TEXT("\\"));
	const FString WinTarget = FPaths::ConvertRelativePathToFull(TargetPath).Replace(TEXT("/"), TEXT("\\"));
	if (!::MoveFileExW(*WinTmp, *WinTarget, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
	{
		const DWORD WinErr = ::GetLastError();
		OutError = FString::Printf(TEXT("Atomic MoveFileExW failed (err=%lu): %s -> %s"), WinErr, *WinTmp, *WinTarget);
		return false;
	}
	return true;
#else
	if (!IFileManager::Get().Move(*TargetPath, *TmpPath, /*bReplace=*/true, /*bEvenIfReadOnly=*/true))
	{
		OutError = FString::Printf(TEXT("Atomic move failed: %s -> %s"), *TmpPath, *TargetPath);
		return false;
	}
	return true;
#endif
}

bool UHalloramaSaveSubsystem::ReadAndApplySave(
	const FString& Path,
	FHalloramaSaveMetadata& OutMeta,
	FString& OutError
)
{
	UHalloramaWorldStateSubsystem* WS = ResolveWorldState();
	if (!WS)
	{
		OutError = TEXT("WorldStateSubsystem unavailable");
		return false;
	}

	FString RawJson;
	if (!FFileHelper::LoadFileToString(RawJson, *Path))
	{
		OutError = FString::Printf(TEXT("Save file not found or unreadable: %s"), *Path);
		return false;
	}

	if (!ValidateSerializedSaveJson(RawJson, OutError))
	{
		return false;
	}

	TSharedPtr<FJsonObject> Root;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RawJson);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
	{
		OutError = FString::Printf(TEXT("Failed to parse save JSON: %s"), *Path);
		return false;
	}

	FHalloramaSaveMetadata Meta;
	Meta.SaveId = Root->GetStringField(TEXT("save_id"));
	Meta.SaveType = Root->GetStringField(TEXT("save_type"));
	Meta.DistrictId = Root->GetStringField(TEXT("district_id"));
	Meta.TimestampUtc = Root->GetStringField(TEXT("timestamp_utc"));

	FString ParentStr;
	if (Root->TryGetStringField(TEXT("parent_save_id"), ParentStr))
	{
		Meta.ParentSaveId = ParentStr;
	}

	FString FogStr;
	if (!Root->TryGetStringField(TEXT("fog_mood"), FogStr) ||
		!HalloramaStringUtil::StringToFogMood(FogStr, Meta.FogMood))
	{
		OutError = FString::Printf(TEXT("Invalid fog_mood in save: %s"), *Path);
		return false;
	}

	double SlotNum = 0.0;
	if (Root->TryGetNumberField(TEXT("slot_index"), SlotNum))
	{
		Meta.SlotIndex = FMath::RoundToInt(SlotNum);
	}
	Root->TryGetStringField(TEXT("anchor_id"), Meta.AnchorId);
	Root->TryGetStringField(TEXT("anchor_label"), Meta.AnchorLabel);

	const TSharedPtr<FJsonObject>* TransformPtr = nullptr;
	if (Root->TryGetObjectField(TEXT("player_transform"), TransformPtr) && TransformPtr)
	{
		const TArray<TSharedPtr<FJsonValue>>* LocArr = nullptr;
		if ((*TransformPtr)->TryGetArrayField(TEXT("location"), LocArr) && LocArr && LocArr->Num() >= 3)
		{
			Meta.Location = FVector((*LocArr)[0]->AsNumber(), (*LocArr)[1]->AsNumber(), (*LocArr)[2]->AsNumber());
		}
		const TArray<TSharedPtr<FJsonValue>>* RotArr = nullptr;
		if ((*TransformPtr)->TryGetArrayField(TEXT("rotation"), RotArr) && RotArr && RotArr->Num() >= 3)
		{
			Meta.Rotation = FRotator((*RotArr)[0]->AsNumber(), (*RotArr)[1]->AsNumber(), (*RotArr)[2]->AsNumber());
		}
	}

	const TSharedPtr<FJsonObject>* WsPtr = nullptr;
	if (Root->TryGetObjectField(TEXT("world_state"), WsPtr) && WsPtr)
	{
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : (*WsPtr)->Values)
		{
			const uint8 Val = static_cast<uint8>(FMath::RoundToInt(Pair.Value->AsNumber()));
			Meta.DeltaWorldState.Add(FName(*Pair.Key), Val);
		}
	}

	const TArray<TSharedPtr<FJsonValue>>* TimersPtr = nullptr;
	if (Root->TryGetArrayField(TEXT("active_timers"), TimersPtr) && TimersPtr)
	{
		for (const TSharedPtr<FJsonValue>& Val : *TimersPtr)
		{
			if (!Val.IsValid() || Val->Type != EJson::Object)
			{
				continue;
			}
			const TSharedPtr<FJsonObject> TObj = Val->AsObject();
			FHalloramaActiveTimer T;
			T.DeadlineId = TObj->GetStringField(TEXT("deadline_id"));
			T.RemainingSec = TObj->GetNumberField(TEXT("remaining_sec"));
			T.bPaused = TObj->GetBoolField(TEXT("paused"));
			Meta.ActiveTimers.Add(T);
		}
	}

	const TSet<FName> EmptyTags;
	const TArray<TSharedPtr<FJsonValue>>* TagArrPtr = nullptr;
	if (Root->TryGetArrayField(TEXT("gameplay_tags"), TagArrPtr) && TagArrPtr)
	{
		for (const TSharedPtr<FJsonValue>& Val : *TagArrPtr)
		{
			if (Val.IsValid() && Val->Type == EJson::String)
			{
				const FName TagName(*Val->AsString());
				if (UHalloramaWorldStateSubsystem::IsValidDynamicTagName(TagName))
				{
					Meta.DynamicGameplayTagNames.Add(TagName);
				}
			}
		}
	}

	// Apply restored state atomically in memory.
	WS->ApplySnapshotForLoad(Meta.DeltaWorldState, FString::Printf(TEXT("load_%s"), *Meta.SaveId));
	WS->ApplyGameplayTagsForLoad(Meta.DynamicGameplayTagNames.Num() > 0 ? Meta.DynamicGameplayTagNames : EmptyTags, FString::Printf(TEXT("load_%s"), *Meta.SaveId));
	Meta.GameplayTags = WS->GetGameplayTags();
	CurrentDistrictId = Meta.DistrictId;
	ActiveTimers = Meta.ActiveTimers;
	if (UHalloramaDeadlineSubsystem* DL = ResolveDeadlineSubsystem())
	{
		DL->RestoreActiveTimersFromLoad(Meta.ActiveTimers);
	}
	FallbackFogMood = Meta.FogMood;
	LastSaveId = Meta.SaveId;

	if (UHalloramaFogControllerComponent* FC = FogControllerPtr.Get())
	{
		FString IgnoredErr;
		FC->SetDistrict(Meta.DistrictId, IgnoredErr);
		FC->SetManualFogMood(Meta.FogMood);
	}

	OutMeta = Meta;
	const FString LoadMsg = Meta.SaveType == TEXT("decision_anchor")
		? FString::Printf(TEXT("Loaded Anchor: %s"), *Meta.AnchorId)
		: FString::Printf(TEXT("Quickloaded [Slot %d]"), Meta.SlotIndex);
	OnSaveEvent.Broadcast(TEXT("save_loaded"), Meta.SlotIndex, false, LoadMsg);

	if (TraceLogger.IsValid())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("save_id"), Meta.SaveId);
		Payload->SetStringField(TEXT("save_type"), Meta.SaveType);
		Payload->SetStringField(TEXT("fog_mood"), HalloramaStringUtil::FogMoodToString(Meta.FogMood));
		Payload->SetNumberField(TEXT("delta_count"), Meta.DeltaWorldState.Num());
		Payload->SetStringField(TEXT("path"), Path);
		TraceLogger->LogEvent(TEXT("save_loaded"), Payload);
	}

	return true;
}

void UHalloramaSaveSubsystem::SetPendingRestoreTransform(const FVector& Location, const FRotator& Rotation)
{
	bHasPendingRestoreTransform = true;
	PendingRestoreLocation = Location;
	PendingRestoreRotation = Rotation;
}

bool UHalloramaSaveSubsystem::ConsumePendingRestoreTransform(FVector& OutLocation, FRotator& OutRotation)
{
	if (!bHasPendingRestoreTransform)
	{
		return false;
	}
	bHasPendingRestoreTransform = false;
	OutLocation = PendingRestoreLocation;
	OutRotation = PendingRestoreRotation;
	return true;
}
