#include "HalloramaFogControllerComponent.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaTraceLogger.h"
#include "HalloramaProtoModule.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Dom/JsonObject.h"
#include "Engine/ExponentialHeightFog.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

UHalloramaFogControllerComponent::UHalloramaFogControllerComponent()
{
	// Strictly dirty-flag driven — zero per-frame polling.
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UHalloramaFogControllerComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	UnbindAllSubscriptions();
	Super::EndPlay(EndPlayReason);
}

void UHalloramaFogControllerComponent::SetTraceLogger(TSharedPtr<FHalloramaTraceLogger> InLogger)
{
	TraceLogger = InLogger.IsValid() ? InLogger : FHalloramaTraceLogger::GetDefault();
}

bool UHalloramaFogControllerComponent::LoadDistrictsFromDir(const FString& DistrictsDir, FString& OutError)
{
	TArray<FString> JsonFiles;
	IFileManager::Get().FindFiles(JsonFiles, *FPaths::Combine(DistrictsDir, TEXT("*.json")), true, false);
	JsonFiles.Sort();

	if (JsonFiles.Num() == 0)
	{
		OutError = FString::Printf(TEXT("No district JSON files found in: %s"), *DistrictsDir);
		return false;
	}

	TMap<FString, FHalloramaDistrictDefinition> ParsedDistricts;
	for (const FString& FileName : JsonFiles)
	{
		const FString FullPath = FPaths::Combine(DistrictsDir, FileName);
		FString RawJson;
		if (!FFileHelper::LoadFileToString(RawJson, *FullPath))
		{
			OutError = FString::Printf(TEXT("Failed to read district file: %s"), *FullPath);
			return false;
		}

		TSharedPtr<FJsonObject> Root;
		TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(RawJson);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			OutError = FString::Printf(TEXT("Invalid JSON in district file: %s"), *FullPath);
			return false;
		}

		FString DistrictId;
		if (!Root->TryGetStringField(TEXT("district_id"), DistrictId) || DistrictId.IsEmpty())
		{
			OutError = FString::Printf(TEXT("Missing 'district_id' in district file: %s"), *FullPath);
			return false;
		}

		FHalloramaDistrictDefinition Def;
		Def.DistrictId = DistrictId;
		Root->TryGetStringField(TEXT("display_name"), Def.DisplayName);

		FString MoodStr;
		if (!Root->TryGetStringField(TEXT("fog_mood"), MoodStr) ||
			!HalloramaStringUtil::StringToFogMood(MoodStr, Def.BaseFogMood))
		{
			OutError = FString::Printf(TEXT("Invalid 'fog_mood' in district '%s' (%s)"), *DistrictId, *FileName);
			return false;
		}

		const TSharedPtr<FJsonObject>* AtmPtr = nullptr;
		if (Root->TryGetObjectField(TEXT("atmosphere"), AtmPtr) && AtmPtr)
		{
			double Num = 0.0;
			if ((*AtmPtr)->TryGetNumberField(TEXT("fog_density"), Num))
			{
				Def.FogDensity = static_cast<float>(Num);
			}
			if ((*AtmPtr)->TryGetNumberField(TEXT("volumetric_scattering"), Num))
			{
				Def.VolumetricScattering = static_cast<float>(Num);
			}
			if ((*AtmPtr)->TryGetNumberField(TEXT("ambient_intensity"), Num))
			{
				Def.AmbientIntensity = static_cast<float>(Num);
			}
			FString Hex;
			if ((*AtmPtr)->TryGetStringField(TEXT("fog_color_hex"), Hex))
			{
				Def.FogColor = HalloramaStringUtil::ParseHexColor(Hex, Def.FogColor);
			}
			if ((*AtmPtr)->TryGetStringField(TEXT("sky_tint_hex"), Hex))
			{
				Def.SkyTint = HalloramaStringUtil::ParseHexColor(Hex, Def.SkyTint);
			}
		}

		const TArray<TSharedPtr<FJsonValue>>* OverridesPtr = nullptr;
		if (Root->TryGetArrayField(TEXT("fog_overrides"), OverridesPtr) && OverridesPtr)
		{
			for (const TSharedPtr<FJsonValue>& EntryVal : *OverridesPtr)
			{
				if (!EntryVal.IsValid() || EntryVal->Type != EJson::Object)
				{
					continue;
				}
				const TSharedPtr<FJsonObject> OvObj = EntryVal->AsObject();
				const TSharedPtr<FJsonObject>* CondPtr = nullptr;
				FString OvMoodStr;
				if (!OvObj->TryGetObjectField(TEXT("condition"), CondPtr) || !CondPtr ||
					!OvObj->TryGetStringField(TEXT("fog_mood"), OvMoodStr))
				{
					OutError = FString::Printf(TEXT("Malformed fog_override in district '%s'"), *DistrictId);
					return false;
				}

				FHalloramaFogOverride Ov;
				if (!HalloramaStringUtil::StringToFogMood(OvMoodStr, Ov.FogMood))
				{
					OutError = FString::Printf(TEXT("Invalid fog_override mood '%s' in district '%s'"), *OvMoodStr, *DistrictId);
					return false;
				}

				const FString VarName = (*CondPtr)->GetStringField(TEXT("var"));
				Ov.Condition.VarKey = FName(*VarName);
				Ov.Condition.Op = (*CondPtr)->GetStringField(TEXT("op"));
				double ValNum = 0.0;
				(*CondPtr)->TryGetNumberField(TEXT("value"), ValNum);
				Ov.Condition.Value = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(ValNum), 0, 255));
				Def.FogOverrides.Add(Ov);
			}
		}

		// Indexed strictly by JSON `district_id`, never by filename assumption.
		ParsedDistricts.Add(DistrictId, Def);
	}

	Districts = MoveTemp(ParsedDistricts);
	return true;
}

bool UHalloramaFogControllerComponent::InitializeController(
	UHalloramaWorldStateSubsystem* InWorldState,
	const FString& InitialDistrictId,
	const FString& DistrictsDirOverride
)
{
	WorldStatePtr = InWorldState;
	if (!TraceLogger.IsValid())
	{
		TraceLogger = FHalloramaTraceLogger::GetDefault();
	}

	const FString Dir = DistrictsDirOverride.IsEmpty()
		? HalloramaRepoPaths::GetDistrictsDir()
		: DistrictsDirOverride;

	FString Err;
	if (!LoadDistrictsFromDir(Dir, Err))
	{
		UE_LOG(LogHallorama, Error, TEXT("FogController failed loading districts: %s"), *Err);
		return false;
	}

	return SetDistrict(InitialDistrictId, Err);
}

bool UHalloramaFogControllerComponent::SetDistrict(const FString& DistrictId, FString& OutError)
{
	if (!Districts.Contains(DistrictId))
	{
		OutError = FString::Printf(TEXT("Unknown district_id '%s'"), *DistrictId);
		return false;
	}

	CurrentDistrictId = DistrictId;
	BindSubscriptionsForCurrentDistrict();
	RecomputeEffectiveMood(TEXT("district_changed"));
	return true;
}

const FHalloramaDistrictDefinition* UHalloramaFogControllerComponent::GetDistrictDefinition(
	const FString& DistrictId
) const
{
	return Districts.Find(DistrictId);
}

TArray<FString> UHalloramaFogControllerComponent::GetLoadedDistrictIds() const
{
	TArray<FString> Keys;
	Districts.GetKeys(Keys);
	Keys.Sort();
	return Keys;
}

void UHalloramaFogControllerComponent::SetManualFogMood(EHalloramaFogMood Mood)
{
	bHasManualOverride = true;
	ManualMood = Mood;
	RecomputeEffectiveMood(TEXT("manual_override"));
}

void UHalloramaFogControllerComponent::ClearManualFogOverride()
{
	bHasManualOverride = false;
	RecomputeEffectiveMood(TEXT("fog_auto"));
}

EHalloramaFogMood UHalloramaFogControllerComponent::EvaluateRuleDrivenMood(const FString& DistrictId) const
{
	const FHalloramaDistrictDefinition* Def = Districts.Find(DistrictId);
	if (!Def)
	{
		return EHalloramaFogMood::CalmMist;
	}

	EHalloramaFogMood Result = Def->BaseFogMood;
	UHalloramaWorldStateSubsystem* WS = WorldStatePtr.Get();
	if (!WS)
	{
		return Result;
	}

	for (const FHalloramaFogOverride& Override : Def->FogOverrides)
	{
		const uint8 CurrentVal = WS->GetVar(Override.Condition.VarKey);
		if (Override.Condition.Evaluate(CurrentVal))
		{
			Result = Override.FogMood;
		}
	}
	return Result;
}

void UHalloramaFogControllerComponent::BindSubscriptionsForCurrentDistrict()
{
	UnbindAllSubscriptions();

	UHalloramaWorldStateSubsystem* WS = WorldStatePtr.Get();
	const FHalloramaDistrictDefinition* Def = Districts.Find(CurrentDistrictId);
	if (!WS || !Def)
	{
		return;
	}

	TSet<FName> UniqueVars;
	for (const FHalloramaFogOverride& Override : Def->FogOverrides)
	{
		UniqueVars.Add(Override.Condition.VarKey);
	}

	for (const FName& VarKey : UniqueVars)
	{
		const FDelegateHandle Handle = WS->SubscribeVar(
			VarKey,
			FOnHalloramaVarChanged::FDelegate::CreateUObject(
				this,
				&UHalloramaFogControllerComponent::HandleSubscribedVarChanged
			)
		);
		ActiveSubscriptions.Emplace(VarKey, Handle);
	}
}

void UHalloramaFogControllerComponent::UnbindAllSubscriptions()
{
	if (UHalloramaWorldStateSubsystem* WS = WorldStatePtr.Get())
	{
		for (const TPair<FName, FDelegateHandle>& Sub : ActiveSubscriptions)
		{
			WS->UnsubscribeVar(Sub.Key, Sub.Value);
		}
	}
	ActiveSubscriptions.Empty();
}

void UHalloramaFogControllerComponent::HandleSubscribedVarChanged(
	FName VarKey,
	uint8 OldValue,
	uint8 NewValue,
	const FString& Reason
)
{
	if (bHasManualOverride)
	{
		return;
	}
	RecomputeEffectiveMood(FString::Printf(TEXT("var_%s_%u_to_%u"), *VarKey.ToString(), OldValue, NewValue));
}

void UHalloramaFogControllerComponent::RecomputeEffectiveMood(const FString& Reason)
{
	const EHalloramaFogMood NewMood = bHasManualOverride
		? ManualMood
		: EvaluateRuleDrivenMood(CurrentDistrictId);

	EffectiveFogMood = NewMood;
	ApplyMoodToWorldFog(NewMood);

	if (TraceLogger.IsValid())
	{
		TSharedPtr<FJsonObject> Payload = MakeShared<FJsonObject>();
		Payload->SetStringField(TEXT("district_id"), CurrentDistrictId);
		Payload->SetStringField(TEXT("fog_mood"), HalloramaStringUtil::FogMoodToString(NewMood));
		Payload->SetBoolField(TEXT("manual_override"), bHasManualOverride);
		Payload->SetStringField(TEXT("reason"), Reason);
		TraceLogger->LogEvent(TEXT("fog_changed"), Payload);
	}

	OnFogMoodChanged.Broadcast(NewMood, bHasManualOverride);
}

void UHalloramaFogControllerComponent::ApplyMoodToWorldFog(EHalloramaFogMood Mood)
{
	UWorld* World = GetWorld();
	if (!World)
	{
		return;
	}

	FLinearColor TargetColor;
	float TargetDensity;
	float TargetScattering;
	switch (Mood)
	{
	case EHalloramaFogMood::CalmMist:
		TargetColor = FLinearColor(0.23f, 0.29f, 0.36f, 1.0f);
		TargetDensity = 0.045f;
		TargetScattering = 2.1f;
		break;
	case EHalloramaFogMood::StormAmber:
		TargetColor = FLinearColor(0.62f, 0.38f, 0.14f, 1.0f);
		TargetDensity = 0.065f;
		TargetScattering = 3.4f;
		break;
	case EHalloramaFogMood::EchoCorrupt:
	default:
		TargetColor = FLinearColor(0.32f, 0.12f, 0.44f, 1.0f);
		TargetDensity = 0.085f;
		TargetScattering = 4.5f;
		break;
	}

	for (TActorIterator<AExponentialHeightFog> It(World); It; ++It)
	{
		if (UExponentialHeightFogComponent* FogComp = It->GetComponent())
		{
			FogComp->SetFogInscatteringColor(TargetColor);
			FogComp->SetFogDensity(TargetDensity);
			FogComp->SetVolumetricFogScatteringDistribution(FMath::Clamp(TargetScattering / 5.0f, 0.0f, 0.9f));
			FogComp->SetVolumetricFog(true);
		}
	}
}
