#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"

class SBorder;
class SProgressBar;
class STextBlock;

/**
 * Minimal pure-Slate gameplay HUD overlay (zero UMG .uasset bloat, zero Tick polling).
 * Updated strictly by UHalloramaHUDSubsystem from subsystem delegates.
 */
class HALLORAMAPROTO_API SHalloramaGameplayHUD : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SHalloramaGameplayHUD) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);

	void SetDistrictBadge(const FString& Text);
	void SetInteractPrompt(const FString& Prompt);
	void SetDeadlineDisplay(bool bVisible, const FString& DeadlineText, float ProgressFraction, const FString& BadgeText);
	void SetSubtitleDisplay(bool bVisible, const FString& Speaker, const FString& Text, bool bAutoDuck);
	void SetToastMessage(const FString& Text);
	void SetCurtainAlpha(float Alpha);
	void SetResourceBars(float StaminaFrac, float FocusFrac);
	void SetAlertStatus(const FString& AlertText);
	void SetActiveTagPill(const FString& TagText);

private:
	TSharedPtr<STextBlock> DistrictText;
	TSharedPtr<SBorder> PromptBox;
	TSharedPtr<STextBlock> PromptText;
	TSharedPtr<SBorder> DeadlineBox;
	TSharedPtr<STextBlock> DeadlineText;
	TSharedPtr<STextBlock> DeadlineBadge;
	TSharedPtr<SProgressBar> DeadlineBar;
	TSharedPtr<SBorder> SubtitleBox;
	TSharedPtr<STextBlock> SubtitleSpeaker;
	TSharedPtr<STextBlock> SubtitleBody;
	TSharedPtr<STextBlock> DuckBadge;
	TSharedPtr<SBorder> ToastBox;
	TSharedPtr<STextBlock> ToastText;
	TSharedPtr<SBorder> CurtainBorder;
	TSharedPtr<SProgressBar> StaminaBar;
	TSharedPtr<SProgressBar> FocusBar;
	TSharedPtr<STextBlock> AlertText;
	TSharedPtr<STextBlock> TagPillText;
};
