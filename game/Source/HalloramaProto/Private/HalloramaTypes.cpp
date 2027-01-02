#include "HalloramaTypes.h"
#include "Dom/JsonObject.h"
#include "HAL/FileManager.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

bool FHalloramaVarCondition::Evaluate(uint8 CurrentValue) const
{
	if (Op == TEXT("==")) return CurrentValue == Value;
	if (Op == TEXT("!=")) return CurrentValue != Value;
	if (Op == TEXT(">=")) return CurrentValue >= Value;
	if (Op == TEXT("<=")) return CurrentValue <= Value;
	if (Op == TEXT(">"))  return CurrentValue > Value;
	if (Op == TEXT("<"))  return CurrentValue < Value;
	return false;
}

FString HalloramaStringUtil::FogMoodToString(EHalloramaFogMood Mood)
{
	switch (Mood)
	{
	case EHalloramaFogMood::CalmMist:    return TEXT("calm_mist");
	case EHalloramaFogMood::StormAmber:  return TEXT("storm_amber");
	case EHalloramaFogMood::EchoCorrupt: return TEXT("echo_corrupt");
	default:                             return TEXT("calm_mist");
	}
}

bool HalloramaStringUtil::StringToFogMood(const FString& InStr, EHalloramaFogMood& OutMood)
{
	const FString Normalized = InStr.TrimStartAndEnd().ToLower();
	if (Normalized == TEXT("calm_mist"))
	{
		OutMood = EHalloramaFogMood::CalmMist;
		return true;
	}
	if (Normalized == TEXT("storm_amber"))
	{
		OutMood = EHalloramaFogMood::StormAmber;
		return true;
	}
	if (Normalized == TEXT("echo_corrupt"))
	{
		OutMood = EHalloramaFogMood::EchoCorrupt;
		return true;
	}
	return false;
}

FString HalloramaStringUtil::PersistenceToString(EHalloramaPersistence Mode)
{
	switch (Mode)
	{
	case EHalloramaPersistence::Echo:     return TEXT("echo");
	case EHalloramaPersistence::Locked:   return TEXT("locked");
	case EHalloramaPersistence::Volatile: return TEXT("volatile");
	default:                              return TEXT("echo");
	}
}

bool HalloramaStringUtil::StringToPersistence(const FString& InStr, EHalloramaPersistence& OutMode)
{
	const FString Normalized = InStr.TrimStartAndEnd().ToLower();
	if (Normalized == TEXT("echo"))
	{
		OutMode = EHalloramaPersistence::Echo;
		return true;
	}
	if (Normalized == TEXT("locked"))
	{
		OutMode = EHalloramaPersistence::Locked;
		return true;
	}
	if (Normalized == TEXT("volatile"))
	{
		OutMode = EHalloramaPersistence::Volatile;
		return true;
	}
	return false;
}

FString HalloramaStringUtil::SetResultToString(EHalloramaSetResult Result)
{
	switch (Result)
	{
	case EHalloramaSetResult::Ok:             return TEXT("ok");
	case EHalloramaSetResult::NoChange:       return TEXT("no_change");
	case EHalloramaSetResult::UnknownKey:     return TEXT("unknown_key");
	case EHalloramaSetResult::LockedRejected: return TEXT("locked_rejected");
	default:                                  return TEXT("unknown");
	}
}

FString HalloramaStringUtil::GetUtcIso8601()
{
	return FDateTime::UtcNow().ToString(TEXT("%Y-%m-%dT%H:%M:%SZ"));
}

FString HalloramaStringUtil::GetUtcCompact()
{
	return FDateTime::UtcNow().ToString(TEXT("%Y%m%dT%H%M%SZ"));
}

FLinearColor HalloramaStringUtil::ParseHexColor(const FString& HexStr, const FLinearColor& Fallback)
{
	const FColor Parsed = FColor::FromHex(HexStr);
	if (HexStr.Len() < 6)
	{
		return Fallback;
	}
	return FLinearColor::FromSRGBColor(Parsed);
}

namespace
{
	FString GDataDirOverrideForTest;
}

FString HalloramaRepoPaths::GetRepoRoot()
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("..")));
}

void HalloramaRepoPaths::SetDataDirOverrideForTest(const FString& InDataDir)
{
	GDataDirOverrideForTest = InDataDir;
}

void HalloramaRepoPaths::ClearDataDirOverrideForTest()
{
	GDataDirOverrideForTest.Empty();
}

FString HalloramaRepoPaths::ResolveActiveDataDir()
{
	if (!GDataDirOverrideForTest.IsEmpty())
	{
		return GDataDirOverrideForTest;
	}
	const FString Root = GetRepoRoot();
	const FString DefaultData = FPaths::Combine(Root, TEXT("data"));
	const FString ActiveCfg = FPaths::Combine(Root, TEXT("games"), TEXT("active_cartridge.json"));
	FString Raw;
	if (!FFileHelper::LoadFileToString(Raw, *ActiveCfg))
	{
		return DefaultData;
	}
	TSharedPtr<FJsonObject> Obj;
	TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Raw);
	if (!FJsonSerializer::Deserialize(Reader, Obj) || !Obj.IsValid())
	{
		return DefaultData;
	}
	FString Cid;
	if (!Obj->TryGetStringField(TEXT("active_cartridge"), Cid) || Cid.IsEmpty() || Cid == TEXT("demo_vertical_slice"))
	{
		return DefaultData;
	}
	if (Cid.Contains(TEXT("..")) || Cid.Contains(TEXT("/")) || Cid.Contains(TEXT("\\")))
	{
		return DefaultData;
	}
	const FString CartData = FPaths::Combine(Root, TEXT("games"), Cid, TEXT("data"));
	return IFileManager::Get().DirectoryExists(*CartData) ? CartData : DefaultData;
}

FString HalloramaRepoPaths::GetWorldVarsPath()
{
	return FPaths::Combine(ResolveActiveDataDir(), TEXT("world_vars.json"));
}

FString HalloramaRepoPaths::GetDistrictsDir()
{
	return FPaths::Combine(ResolveActiveDataDir(), TEXT("districts"));
}

FString HalloramaRepoPaths::GetEntitiesDir()
{
	return FPaths::Combine(ResolveActiveDataDir(), TEXT("entities"));
}

FString HalloramaRepoPaths::GetMissionsDir()
{
	return FPaths::Combine(ResolveActiveDataDir(), TEXT("missions"));
}

FString HalloramaRepoPaths::GetCutscenesDir()
{
	return FPaths::Combine(ResolveActiveDataDir(), TEXT("cutscenes"));
}

FString HalloramaRepoPaths::GetSignalsDir()
{
	return FPaths::Combine(ResolveActiveDataDir(), TEXT("signals"));
}

FString HalloramaRepoPaths::GetAbilitiesDir()
{
	return FPaths::Combine(ResolveActiveDataDir(), TEXT("abilities"));
}

FString HalloramaRepoPaths::GetAnimSequencesDir()
{
	return FPaths::Combine(ResolveActiveDataDir(), TEXT("animation_sequences"));
}

FString HalloramaRepoPaths::GetAiBehaviorsDir()
{
	return FPaths::Combine(ResolveActiveDataDir(), TEXT("ai_behaviors"));
}

FString HalloramaRepoPaths::GetDialogueTreesDir()
{
	return FPaths::Combine(ResolveActiveDataDir(), TEXT("dialogue_trees"));
}

FString HalloramaRepoPaths::GetDestructionRulesDir()
{
	return FPaths::Combine(ResolveActiveDataDir(), TEXT("destruction_rules"));
}

FString HalloramaRepoPaths::GetLogsDir()
{
	return FPaths::Combine(GetRepoRoot(), TEXT("logs"));
}

FString HalloramaRepoPaths::GetRuntimeLogPath()
{
	return FPaths::Combine(GetLogsDir(), TEXT("runtime.jsonl"));
}

FString HalloramaRepoPaths::GetDefaultSaveDir()
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectSavedDir(), TEXT("SaveGames")));
}
