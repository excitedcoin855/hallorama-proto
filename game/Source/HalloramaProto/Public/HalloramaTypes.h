#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"

enum class EHalloramaSetResult : uint8
{
	Ok,
	NoChange,
	UnknownKey,
	LockedRejected
};

enum class EHalloramaPersistence : uint8
{
	Echo,
	Locked,
	Volatile
};

enum class EHalloramaFogMood : uint8
{
	CalmMist,
	StormAmber,
	EchoCorrupt
};

struct HALLORAMAPROTO_API FHalloramaVarDefinition
{
	FName Key;
	FString EntityId;
	uint8 DefaultValue = 0;
	EHalloramaPersistence Persistence = EHalloramaPersistence::Echo;
	TMap<uint8, FString> States;
	FString Description;
};

struct HALLORAMAPROTO_API FHalloramaVarCondition
{
	FName VarKey;
	FString Op;
	uint8 Value = 0;

	/** Evaluates all 6 SCHEMA.json comparison operators: ==, !=, >=, <=, >, <. */
	bool Evaluate(uint8 CurrentValue) const;
};

struct HALLORAMAPROTO_API FHalloramaFogOverride
{
	FHalloramaVarCondition Condition;
	EHalloramaFogMood FogMood = EHalloramaFogMood::CalmMist;
};

struct HALLORAMAPROTO_API FHalloramaDistrictDefinition
{
	FString DistrictId;
	FString DisplayName;
	EHalloramaFogMood BaseFogMood = EHalloramaFogMood::CalmMist;
	TArray<FHalloramaFogOverride> FogOverrides;
	float FogDensity = 0.045f;
	FLinearColor FogColor = FLinearColor(0.23f, 0.29f, 0.36f, 1.0f);
	float VolumetricScattering = 2.0f;
	FLinearColor SkyTint = FLinearColor(0.37f, 0.45f, 0.52f, 1.0f);
	float AmbientIntensity = 0.65f;
};

struct HALLORAMAPROTO_API FHalloramaActiveTimer
{
	FString DeadlineId;
	double RemainingSec = 0.0;
	bool bPaused = false;
};

struct HALLORAMAPROTO_API FHalloramaSaveMetadata
{
	FString SaveId;
	FString SaveType; // "quick_ring" | "decision_anchor"
	FString ParentSaveId; // Empty string serializes as JSON null
	EHalloramaFogMood FogMood = EHalloramaFogMood::CalmMist;
	FString DistrictId = TEXT("D01");
	int32 SlotIndex = INDEX_NONE; // 0..4 for quick_ring
	FString AnchorId;
	FString AnchorLabel;
	FString TimestampUtc;
	FVector Location = FVector::ZeroVector;
	FRotator Rotation = FRotator::ZeroRotator;
	TArray<FHalloramaActiveTimer> ActiveTimers;
	TMap<FName, uint8> DeltaWorldState;
	TSet<FName> DynamicGameplayTagNames;
	FGameplayTagContainer GameplayTags;
};

UENUM(BlueprintType)
enum class EHalloramaInteractAction : uint8
{
	SetWorldVar,
	SkyWarp,
	AriaRescueOrBeacon,
	EmitSignal,
	PlayCutscene,
	StartDialogue
};

struct HALLORAMAPROTO_API FHalloramaEntityInteractionConfig
{
	bool bHasExplicitConfig = false;
	EHalloramaInteractAction ActionType = EHalloramaInteractAction::SetWorldVar;
	FString Label;
	FName TargetVarKey;
	uint8 TargetStateValue = 1;
	FString TriggerDeadlineId;
	FString TriggerCutsceneId;
	FString TriggerDialogueTreeId;
	FString TargetDistrictId;
	FString EmitSignalId;
	float WarpDurationSec = 0.8f;
	float TriggerRadius = 220.0f;
};

namespace HalloramaStringUtil
{
	HALLORAMAPROTO_API FString FogMoodToString(EHalloramaFogMood Mood);
	HALLORAMAPROTO_API bool StringToFogMood(const FString& InStr, EHalloramaFogMood& OutMood);
	HALLORAMAPROTO_API FString PersistenceToString(EHalloramaPersistence Mode);
	HALLORAMAPROTO_API bool StringToPersistence(const FString& InStr, EHalloramaPersistence& OutMode);
	HALLORAMAPROTO_API FString SetResultToString(EHalloramaSetResult Result);
	HALLORAMAPROTO_API FString GetUtcIso8601();
	HALLORAMAPROTO_API FString GetUtcCompact();
	HALLORAMAPROTO_API FLinearColor ParseHexColor(const FString& HexStr, const FLinearColor& Fallback);
}

namespace HalloramaRepoPaths
{
	HALLORAMAPROTO_API FString GetRepoRoot();
	HALLORAMAPROTO_API FString ResolveActiveDataDir();
	HALLORAMAPROTO_API void SetDataDirOverrideForTest(const FString& InDataDir);
	HALLORAMAPROTO_API void ClearDataDirOverrideForTest();
	HALLORAMAPROTO_API FString GetWorldVarsPath();
	HALLORAMAPROTO_API FString GetDistrictsDir();
	HALLORAMAPROTO_API FString GetEntitiesDir();
	HALLORAMAPROTO_API FString GetMissionsDir();
	HALLORAMAPROTO_API FString GetCutscenesDir();
	HALLORAMAPROTO_API FString GetSignalsDir();
	HALLORAMAPROTO_API FString GetAbilitiesDir();
	HALLORAMAPROTO_API FString GetAnimSequencesDir();
	HALLORAMAPROTO_API FString GetAiBehaviorsDir();
	HALLORAMAPROTO_API FString GetDialogueTreesDir();
	HALLORAMAPROTO_API FString GetDestructionRulesDir();
	HALLORAMAPROTO_API FString GetLogsDir();
	HALLORAMAPROTO_API FString GetRuntimeLogPath();
	HALLORAMAPROTO_API FString GetDefaultSaveDir();
}

/** RAII helper for deterministic cartridge data path overrides in Automation Tests. */
struct HALLORAMAPROTO_API FHalloramaScopedDataDirOverride
{
	explicit FHalloramaScopedDataDirOverride(const FString& InDataDir)
	{
		HalloramaRepoPaths::SetDataDirOverrideForTest(InDataDir);
	}
	~FHalloramaScopedDataDirOverride()
	{
		HalloramaRepoPaths::ClearDataDirOverrideForTest();
	}
};
