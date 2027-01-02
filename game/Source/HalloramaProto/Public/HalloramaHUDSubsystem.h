#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "TimerManager.h"
#include "HalloramaTypes.h"
#include "HalloramaDeadlineSubsystem.h"
#include "HalloramaSkyWarpSubsystem.h"
#include "HalloramaHUDSubsystem.generated.h"

class SHalloramaGameplayHUD;

/**
 * Pure-Slate HUD coordinator driven strictly by subsystem delegates (zero Tick polling).
 * Safe under headless -NullRHI runs: exposes read-only snapshots for Automation Tests.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaHUDSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void SetDistrictInfo(const FString& DistrictId, EHalloramaFogMood FogMood);
	void SetInteractPrompt(const FString& PromptText);
	void ShowToast(const FString& Message, float DurationSec = 2.8f);
	void ClearToast();
	void SetResourceBars(float Stamina, float MaxStamina, float Focus, float MaxFocus);
	void SetAlertStatusText(const FString& AlertText);
	void SetActiveTagPill(const FString& TagText);

	// Read-only snapshots for headless Automation Tests
	FString GetDistrictBadgeText() const { return LastDistrictBadge; }
	FString GetInteractPrompt() const { return LastInteractPrompt; }
	FString GetToastText() const { return LastToastText; }
	FString GetSubtitleText() const { return LastSubtitleText; }
	FString GetAlertStatusText() const { return LastAlertStatus; }
	FString GetActiveTagPill() const { return LastTagPill; }
	float GetStaminaFraction() const { return LastStaminaFrac; }
	float GetFocusFraction() const { return LastFocusFrac; }
	bool IsMusicDuckIndicatorActive() const { return bLastAutoDuck; }
	float GetCurtainAlpha() const { return LastCurtainAlpha; }
	bool IsDeadlineVisible() const { return bLastDeadlineActive; }
	double GetActiveDeadlineSec() const { return LastDeadlineSec; }

private:
	void HandleDeadlineChanged(const FString& DeadlineId, bool bActive, double RemainingSec, bool bPaused, EHalloramaDifficultyMode Mode);
	void HandleDialogueFired(const FString& CueId, const FString& Speaker, const FString& Text);
	void HandleDialogueEnded(const FString& CueId);
	void HandleMusicDuckChanged(bool bDucked);
	void HandleCutsceneStateChanged(const FString& CutsceneId, bool bPlaying, double DurationSec, bool bAutoDuck);
	void HandleSaveEvent(const FString& EventType, int32 Slot, bool bClamped, const FString& Message);
	void HandleWarpCurtainChanged(float Alpha, EHalloramaWarpPhase Phase);
	void HandleFogChanged(EHalloramaFogMood NewMood, bool bManual);

	TSharedPtr<SHalloramaGameplayHUD> HudWidget;
	FTimerHandle ToastTimerHandle;

	FString CurrentDistrictId = TEXT("D01");
	FString LastDistrictBadge = TEXT("D01 | calm_mist");
	FString LastInteractPrompt;
	FString LastToastText;
	FString LastSubtitleSpeaker;
	FString LastSubtitleText;
	bool bLastAutoDuck = false;
	float LastCurtainAlpha = 0.0f;
	bool bLastDeadlineActive = false;
	double LastDeadlineSec = 0.0;
	float LastStaminaFrac = 1.0f;
	float LastFocusFrac = 1.0f;
	FString LastAlertStatus = TEXT("UNAWARE");
	FString LastTagPill;

	FDelegateHandle DeadlineHandle;
	FDelegateHandle DialogueFiredHandle;
	FDelegateHandle DialogueEndedHandle;
	FDelegateHandle DuckHandle;
	FDelegateHandle CutsceneHandle;
	FDelegateHandle SaveHandle;
	FDelegateHandle WarpHandle;
	FDelegateHandle FogHandle;
};
