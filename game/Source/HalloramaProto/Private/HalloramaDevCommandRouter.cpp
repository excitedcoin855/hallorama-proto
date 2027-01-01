#include "HalloramaDevCommandRouter.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "HalloramaSkyWarpSubsystem.h"
#include "HalloramaDeadlineSubsystem.h"
#include "HalloramaCutsceneSubsystem.h"
#include "HalloramaTraceLogger.h"
#include "Dom/JsonObject.h"
#include "Engine/GameInstance.h"

static void LogDevCmd(
	const TSharedPtr<FHalloramaTraceLogger>& Logger,
	const FString& Cmd,
	bool bOk,
	const FString& Message
)
{
	if (!Logger.IsValid())
	{
		return;
	}
	TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
	Payload->SetStringField(TEXT("cmd"), Cmd);
	Payload->SetBoolField(TEXT("ok"), bOk);
	Payload->SetStringField(TEXT("result"), Message);
	Logger->LogEvent(TEXT("dev_cmd"), Payload);
}

bool FHalloramaDevCommandRouter::Execute(
	const FString& CommandLine,
	UHalloramaWorldStateSubsystem* WorldState,
	UHalloramaSaveSubsystem* SaveSubsystem,
	UHalloramaFogControllerComponent* FogController,
	FString& OutMessage,
	TSharedPtr<FHalloramaTraceLogger> TraceLogger,
	UHalloramaSkyWarpSubsystem* SkyWarp,
	UHalloramaDeadlineSubsystem* Deadlines,
	UHalloramaCutsceneSubsystem* Cutscenes
)
{
	const FString Trimmed = CommandLine.TrimStartAndEnd();
	if (Trimmed.IsEmpty())
	{
		OutMessage = TEXT("Empty command. Try: AB=2, LA=1 | fog storm_amber | fog auto | quicksave | quickload 0 | state");
		return false;
	}

	if (!TraceLogger.IsValid())
	{
		TraceLogger = FHalloramaTraceLogger::GetDefault();
	}

	// Batch variable assignments: e.g. "AB=2, LA=1, SV=2"
	if (Trimmed.Contains(TEXT("=")))
	{
		if (!WorldState)
		{
			OutMessage = TEXT("WorldStateSubsystem unavailable");
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}

		TArray<FString> Pairs;
		Trimmed.ParseIntoArray(Pairs, TEXT(","), true);
		TArray<FString> Results;
		bool bAllOk = true;

		for (const FString& RawPair : Pairs)
		{
			FString KeyStr, ValStr;
			if (!RawPair.Split(TEXT("="), &KeyStr, &ValStr))
			{
				bAllOk = false;
				Results.Add(FString::Printf(TEXT("bad:%s"), *RawPair.TrimStartAndEnd()));
				continue;
			}
			KeyStr = KeyStr.TrimStartAndEnd().ToUpper();
			ValStr = ValStr.TrimStartAndEnd();
			if (!ValStr.IsNumeric())
			{
				bAllOk = false;
				Results.Add(FString::Printf(TEXT("%s=nan"), *KeyStr));
				continue;
			}
			const int32 ParsedInt = FCString::Atoi(*ValStr);
			if (ParsedInt < 0 || ParsedInt > 255)
			{
				bAllOk = false;
				Results.Add(FString::Printf(TEXT("%s=out_of_range(%d)"), *KeyStr, ParsedInt));
				continue;
			}

			const EHalloramaSetResult Res = WorldState->SetVar(
				FName(*KeyStr),
				static_cast<uint8>(ParsedInt),
				TEXT("dev_bar")
			);
			Results.Add(FString::Printf(TEXT("%s->%d(%s)"), *KeyStr, ParsedInt, *HalloramaStringUtil::SetResultToString(Res)));
			if (Res == EHalloramaSetResult::UnknownKey || Res == EHalloramaSetResult::LockedRejected)
			{
				bAllOk = false;
			}
		}

		OutMessage = FString::Join(Results, TEXT("; "));
		LogDevCmd(TraceLogger, Trimmed, bAllOk, OutMessage);
		return bAllOk;
	}

	TArray<FString> Tokens;
	Trimmed.ParseIntoArrayWS(Tokens);
	const FString Verb = Tokens[0].ToLower();

	if (Verb == TEXT("fog"))
	{
		if (Tokens.Num() < 2)
		{
			OutMessage = TEXT("Usage: fog <calm_mist|storm_amber|echo_corrupt|auto>");
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		const FString Arg = Tokens[1].ToLower();
		if (Arg == TEXT("auto"))
		{
			if (FogController)
			{
				FogController->ClearManualFogOverride();
				const EHalloramaFogMood Effective = FogController->GetEffectiveFogMood();
				OutMessage = FString::Printf(TEXT("fog=auto(%s)"), *HalloramaStringUtil::FogMoodToString(Effective));
			}
			else
			{
				OutMessage = TEXT("fog=auto (no FogController bound)");
			}
			LogDevCmd(TraceLogger, Trimmed, true, OutMessage);
			return true;
		}

		EHalloramaFogMood Mood;
		if (!HalloramaStringUtil::StringToFogMood(Arg, Mood))
		{
			OutMessage = FString::Printf(TEXT("Unknown fog mood '%s'"), *Arg);
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}

		if (FogController)
		{
			FogController->SetManualFogMood(Mood);
		}
		if (SaveSubsystem)
		{
			SaveSubsystem->SetCurrentFogMood(Mood);
		}
		OutMessage = FString::Printf(TEXT("fog=%s (manual)"), *HalloramaStringUtil::FogMoodToString(Mood));
		LogDevCmd(TraceLogger, Trimmed, true, OutMessage);
		return true;
	}

	if (Verb == TEXT("district"))
	{
		if (Tokens.Num() < 2)
		{
			OutMessage = TEXT("Usage: district <D01..D12>");
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		const FString DistrictId = Tokens[1].ToUpper();
		FString Err;
		if (FogController && !FogController->SetDistrict(DistrictId, Err))
		{
			OutMessage = Err;
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		if (SaveSubsystem)
		{
			SaveSubsystem->SetCurrentDistrictId(DistrictId);
		}
		OutMessage = FString::Printf(TEXT("district=%s"), *DistrictId);
		LogDevCmd(TraceLogger, Trimmed, true, OutMessage);
		return true;
	}

	if (Verb == TEXT("warp"))
	{
		if (Tokens.Num() < 2)
		{
			OutMessage = TEXT("Usage: warp <D01..D12>");
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		const FString TargetDistrict = Tokens[1].ToUpper();
		if (!SkyWarp && SaveSubsystem)
		{
			if (UGameInstance* GI = SaveSubsystem->GetGameInstance())
			{
				SkyWarp = GI->GetSubsystem<UHalloramaSkyWarpSubsystem>();
			}
		}
		if (!SkyWarp)
		{
			OutMessage = TEXT("SkyWarpSubsystem unavailable");
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		const bool bStarted = SkyWarp->BeginWarp(TargetDistrict);
		OutMessage = bStarted
			? FString::Printf(TEXT("warping to %s"), *TargetDistrict)
			: FString::Printf(TEXT("warp to %s rejected (busy or unknown district)"), *TargetDistrict);
		LogDevCmd(TraceLogger, Trimmed, bStarted, OutMessage);
		return bStarted;
	}

	if (Verb == TEXT("starttimer") || Verb == TEXT("advancetimer") || Verb == TEXT("difficulty") || Verb == TEXT("cutscene") || Verb == TEXT("rescue"))
	{
		if (!Deadlines && SaveSubsystem)
		{
			if (UGameInstance* GI = SaveSubsystem->GetGameInstance())
			{
				Deadlines = GI->GetSubsystem<UHalloramaDeadlineSubsystem>();
			}
		}

		if (Verb == TEXT("starttimer"))
		{
			if (!Deadlines || Tokens.Num() < 2)
			{
				OutMessage = TEXT("Usage: starttimer <deadline_id>");
				LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
				return false;
			}
			FString Err;
			const bool bOk = Deadlines->StartDeadline(Tokens[1], Err);
			OutMessage = bOk ? FString::Printf(TEXT("started %s (rem=%.2fs)"), *Tokens[1], Deadlines->GetRemainingSec(Tokens[1])) : Err;
			LogDevCmd(TraceLogger, Trimmed, bOk, OutMessage);
			return bOk;
		}
		if (Verb == TEXT("advancetimer"))
		{
			if (!Deadlines || Tokens.Num() < 3)
			{
				OutMessage = TEXT("Usage: advancetimer <deadline_id> <sec>");
				LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
				return false;
			}
			FString Err;
			const double Sec = FCString::Atod(*Tokens[2]);
			const bool bOk = Deadlines->AdvanceTimer(Tokens[1], Sec, Err);
			OutMessage = bOk ? FString::Printf(TEXT("advanced %s by %.2fs (active=%s, rem=%.2fs)"),
				*Tokens[1], Sec, Deadlines->IsDeadlineActive(Tokens[1]) ? TEXT("true") : TEXT("false"), Deadlines->GetRemainingSec(Tokens[1])) : Err;
			LogDevCmd(TraceLogger, Trimmed, bOk, OutMessage);
			return bOk;
		}
		if (Verb == TEXT("difficulty"))
		{
			if (!Deadlines || Tokens.Num() < 2)
			{
				OutMessage = TEXT("Usage: difficulty <normal|relaxed|nofail>");
				LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
				return false;
			}
			const FString M = Tokens[1].ToLower();
			if (M == TEXT("normal")) Deadlines->SetDifficultyMode(EHalloramaDifficultyMode::Normal);
			else if (M == TEXT("relaxed")) Deadlines->SetDifficultyMode(EHalloramaDifficultyMode::Relaxed);
			else if (M == TEXT("nofail")) Deadlines->SetDifficultyMode(EHalloramaDifficultyMode::NoFail);
			else
			{
				OutMessage = FString::Printf(TEXT("Unknown difficulty '%s'"), *M);
				LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
				return false;
			}
			OutMessage = FString::Printf(TEXT("difficulty=%s (drain=%.3f)"), *M, Deadlines->GetDrainRate());
			LogDevCmd(TraceLogger, Trimmed, true, OutMessage);
			return true;
		}
		if (Verb == TEXT("cutscene"))
		{
			if (!Deadlines || Tokens.Num() < 2)
			{
				OutMessage = TEXT("Usage: cutscene <on|off>");
				LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
				return false;
			}
			const FString Arg = Tokens[1].ToLower();
			const bool bOn = (Arg == TEXT("on") || Arg == TEXT("true") || Arg == TEXT("1"));
			Deadlines->SetInCutscene(bOn);
			OutMessage = FString::Printf(TEXT("cutscene=%s"), bOn ? TEXT("on") : TEXT("off"));
			LogDevCmd(TraceLogger, Trimmed, true, OutMessage);
			return true;
		}
		if (Verb == TEXT("rescue"))
		{
			if (!WorldState)
			{
				OutMessage = TEXT("WorldStateSubsystem unavailable");
				LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
				return false;
			}
			const EHalloramaSetResult Res = WorldState->SetVar(TEXT("SV"), 1, TEXT("aria_rescued_in_time"));
			const bool bOk = (Res == EHalloramaSetResult::Ok || Res == EHalloramaSetResult::NoChange);
			OutMessage = FString::Printf(TEXT("rescue -> SV=%u (%s)"), WorldState->GetVar(TEXT("SV")), *HalloramaStringUtil::SetResultToString(Res));
			LogDevCmd(TraceLogger, Trimmed, bOk, OutMessage);
			return bOk;
		}
	}

	if (Verb == TEXT("playcutscene") || Verb == TEXT("advancecutscene") || Verb == TEXT("stopcutscene"))
	{
		if (!Cutscenes && SaveSubsystem)
		{
			if (UGameInstance* GI = SaveSubsystem->GetGameInstance())
			{
				Cutscenes = GI->GetSubsystem<UHalloramaCutsceneSubsystem>();
			}
		}
		if (!Cutscenes)
		{
			OutMessage = TEXT("CutsceneSubsystem unavailable");
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		if (Verb == TEXT("playcutscene"))
		{
			if (Tokens.Num() < 2)
			{
				OutMessage = TEXT("Usage: playcutscene <cutscene_id>");
				LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
				return false;
			}
			FString Err;
			const bool bOk = Cutscenes->PlayCutscene(Tokens[1], Err);
			OutMessage = bOk ? FString::Printf(TEXT("playing %s"), *Tokens[1]) : Err;
			LogDevCmd(TraceLogger, Trimmed, bOk, OutMessage);
			return bOk;
		}
		if (Verb == TEXT("advancecutscene"))
		{
			if (Tokens.Num() < 2)
			{
				OutMessage = TEXT("Usage: advancecutscene <sec>");
				LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
				return false;
			}
			FString Err;
			const double Sec = FCString::Atod(*Tokens[1]);
			const bool bOk = Cutscenes->AdvanceCutscene(Sec, Err);
			OutMessage = bOk ? FString::Printf(TEXT("cursor=%.2fs playing=%s ducked=%s"),
				Cutscenes->GetCursorSec(), Cutscenes->IsPlaying() ? TEXT("true") : TEXT("false"), Cutscenes->IsMusicDucked() ? TEXT("true") : TEXT("false")) : Err;
			LogDevCmd(TraceLogger, Trimmed, bOk, OutMessage);
			return bOk;
		}
		if (Verb == TEXT("stopcutscene"))
		{
			const bool bOk = Cutscenes->StopCutscene(TEXT("dev_bar_stop"));
			OutMessage = bOk ? FString::Printf(TEXT("stopped (end=%s)"), *Cutscenes->GetLastMusicEndBehavior()) : TEXT("no active cutscene");
			LogDevCmd(TraceLogger, Trimmed, bOk, OutMessage);
			return bOk;
		}
	}

	if (Verb == TEXT("quicksave"))
	{
		if (!SaveSubsystem)
		{
			OutMessage = TEXT("SaveSubsystem unavailable");
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		FString Path, Err;
		FHalloramaSaveMetadata Meta;
		if (!SaveSubsystem->SaveQuickRing(Path, Meta, Err))
		{
			OutMessage = Err;
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		OutMessage = FString::Printf(TEXT("saved slot %d -> %s"), Meta.SlotIndex, *Meta.SaveId);
		LogDevCmd(TraceLogger, Trimmed, true, OutMessage);
		return true;
	}

	if (Verb == TEXT("quickload"))
	{
		if (!SaveSubsystem || Tokens.Num() < 2)
		{
			OutMessage = TEXT("Usage: quickload <0..4>");
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		const int32 Slot = FCString::Atoi(*Tokens[1]);
		FString Err;
		FHalloramaSaveMetadata Meta;
		if (!SaveSubsystem->LoadQuickRing(Slot, Meta, Err))
		{
			OutMessage = Err;
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		OutMessage = FString::Printf(TEXT("loaded slot %d <- %s"), Slot, *Meta.SaveId);
		LogDevCmd(TraceLogger, Trimmed, true, OutMessage);
		return true;
	}

	if (Verb == TEXT("anchor"))
	{
		if (!SaveSubsystem || Tokens.Num() < 2)
		{
			OutMessage = TEXT("Usage: anchor <anchor_id> [label]");
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		const FString AnchorId = Tokens[1];
		FString Label;
		if (Tokens.Num() > 2)
		{
			TArray<FString> Rest;
			for (int32 i = 2; i < Tokens.Num(); ++i)
			{
				Rest.Add(Tokens[i]);
			}
			Label = FString::Join(Rest, TEXT(" "));
		}
		FString Path, Err;
		FHalloramaSaveMetadata Meta;
		if (!SaveSubsystem->SaveDecisionAnchor(AnchorId, Label, Path, Meta, Err))
		{
			OutMessage = Err;
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		OutMessage = FString::Printf(TEXT("anchor saved: %s"), *Meta.AnchorId);
		LogDevCmd(TraceLogger, Trimmed, true, OutMessage);
		return true;
	}

	if (Verb == TEXT("loadanchor"))
	{
		if (!SaveSubsystem || Tokens.Num() < 2)
		{
			OutMessage = TEXT("Usage: loadanchor <anchor_id>");
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		FString Err;
		FHalloramaSaveMetadata Meta;
		if (!SaveSubsystem->LoadDecisionAnchor(Tokens[1], Meta, Err))
		{
			OutMessage = Err;
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		OutMessage = FString::Printf(TEXT("anchor loaded: %s"), *Meta.AnchorId);
		LogDevCmd(TraceLogger, Trimmed, true, OutMessage);
		return true;
	}

	if (Verb == TEXT("timer"))
	{
		if (!SaveSubsystem || Tokens.Num() < 3)
		{
			OutMessage = TEXT("Usage: timer <deadline_id> <remaining_sec> [true|false]");
			LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
			return false;
		}
		const double Remaining = FCString::Atod(*Tokens[2]);
		const bool bPaused = (Tokens.Num() >= 4) && Tokens[3].ToBool();
		SaveSubsystem->SetActiveTimer(Tokens[1], Remaining, bPaused);
		OutMessage = FString::Printf(TEXT("timer %s=%.2f paused=%s"), *Tokens[1], Remaining, bPaused ? TEXT("true") : TEXT("false"));
		LogDevCmd(TraceLogger, Trimmed, true, OutMessage);
		return true;
	}

	if (Verb == TEXT("state"))
	{
		const FString Delta = WorldState ? WorldState->FormatDeltaSummary() : TEXT("n/a");
		const FString Dist = SaveSubsystem ? SaveSubsystem->GetCurrentDistrictId() : TEXT("n/a");
		const FString Fog = FogController
			? HalloramaStringUtil::FogMoodToString(FogController->GetEffectiveFogMood())
			: (SaveSubsystem ? HalloramaStringUtil::FogMoodToString(SaveSubsystem->GetCurrentFogMood()) : TEXT("n/a"));
		const FString LastId = SaveSubsystem ? (SaveSubsystem->GetLastSaveId().IsEmpty() ? TEXT("null") : SaveSubsystem->GetLastSaveId()) : TEXT("n/a");
		const int32 NextSlot = SaveSubsystem ? SaveSubsystem->GetNextRingSlot() : -1;
		OutMessage = FString::Printf(TEXT("%s | fog=%s | %s | last=%s | next_slot=%d"), *Dist, *Fog, *Delta, *LastId, NextSlot);
		LogDevCmd(TraceLogger, Trimmed, true, OutMessage);
		return true;
	}

	OutMessage = FString::Printf(TEXT("Unknown command: %s"), *Verb);
	LogDevCmd(TraceLogger, Trimmed, false, OutMessage);
	return false;
}
