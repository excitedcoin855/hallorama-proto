#include "HalloramaTypes.h"
#include "Misc/Paths.h"
#include "Misc/DateTime.h"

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

FString HalloramaRepoPaths::GetRepoRoot()
{
	return FPaths::ConvertRelativePathToFull(FPaths::Combine(FPaths::ProjectDir(), TEXT("..")));
}

FString HalloramaRepoPaths::GetWorldVarsPath()
{
	return FPaths::Combine(GetRepoRoot(), TEXT("data"), TEXT("world_vars.json"));
}

FString HalloramaRepoPaths::GetDistrictsDir()
{
	return FPaths::Combine(GetRepoRoot(), TEXT("data"), TEXT("districts"));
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
