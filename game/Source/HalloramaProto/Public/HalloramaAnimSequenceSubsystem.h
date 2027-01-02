#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "HalloramaAnimSequenceSubsystem.generated.h"

class UHalloramaSignalBusSubsystem;
class FHalloramaTraceLogger;

struct HALLORAMAPROTO_API FHalloramaAnimClipDef
{
	FString ClipId;
	FString AssetRef;
	double DurationSec = 0.0;
	double BlendInSec = 0.0;
	double BlendOutSec = 0.0;
	double CancelWindowSec = 0.0;
};

struct HALLORAMAPROTO_API FHalloramaAnimNotifyDef
{
	double AtSec = 0.0;
	FString NotifyType; // signal | audio | vfx | window_open | window_close
	FString EmitSignal;
	FString AudioRef;
	FString VfxCue;
};

struct HALLORAMAPROTO_API FHalloramaAnimSequenceDef
{
	FString AnimSeqId;
	FString RigProfile;
	FString AssetRef;
	double DurationSec = 1.0;
	bool bRootMotion = false;
	TArray<FName> LocomotionTags;
	TArray<FHalloramaAnimClipDef> Clips;
	TArray<FHalloramaAnimNotifyDef> Notifies;
};

struct HALLORAMAPROTO_API FHalloramaActiveAnimState
{
	FString AnimSeqId;
	double CursorSec = 0.0;
	bool bCancelWindowOpen = false;
	TSet<int32> FiredNotifyIndices;
};

DECLARE_MULTICAST_DELEGATE_ThreeParams(
	FOnHalloramaAnimNotifyFired,
	const FString& /*AnimSeqId*/,
	const FString& /*NotifyType*/,
	const FString& /*Payload*/
);

/**
 * Composite animation sequence runtime (α+β+γ+δ clips, blend/cancel windows, notifies).
 * Softly ready for UE 5.8 PoseSearch/MotionWarping/GASP clips without hard asset dependencies.
 * Zero Tick polling: deterministic AdvanceSequence() for headless tests.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaAnimSequenceSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void SetDependenciesForTest(UHalloramaSignalBusSubsystem* InSB, TSharedPtr<FHalloramaTraceLogger> InLogger = nullptr);
	bool LoadSequencesFromDir(const FString& AnimDir, FString& OutError);

	bool PlaySequence(FName OwnerKey, const FString& AnimSeqId, FString& OutError);
	bool AdvanceSequence(FName OwnerKey, double DeltaSec);
	void StopSequence(FName OwnerKey);

	bool IsPlaying(FName OwnerKey) const { return ActiveStates.Contains(OwnerKey); }
	bool IsInCancelWindow(FName OwnerKey) const;
	TArray<FName> GetLocomotionTags(const FString& AnimSeqId) const;
	double GetCursorSec(FName OwnerKey) const;
	const FHalloramaAnimSequenceDef* GetSequenceDef(const FString& AnimSeqId) const { return Sequences.Find(AnimSeqId); }

	FOnHalloramaAnimNotifyFired OnAnimNotifyFired;

private:
	UHalloramaSignalBusSubsystem* ResolveSignalBus() const;
	void UpdateCancelWindow(const FHalloramaAnimSequenceDef& Def, FHalloramaActiveAnimState& State);

	TMap<FString, FHalloramaAnimSequenceDef> Sequences;
	TMap<FName, FHalloramaActiveAnimState> ActiveStates;
	TWeakObjectPtr<UHalloramaSignalBusSubsystem> SignalBusOverride;
	TSharedPtr<FHalloramaTraceLogger> TraceLogger;
};
