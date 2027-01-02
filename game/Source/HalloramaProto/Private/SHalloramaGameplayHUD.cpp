#include "SHalloramaGameplayHUD.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"

void SHalloramaGameplayHUD::Construct(const FArguments&)
{
	SetVisibility(EVisibility::HitTestInvisible);

	ChildSlot
	[
		SNew(SOverlay)

		// Full-screen Sky-Warp fade curtain
		+ SOverlay::Slot()
		.HAlign(HAlign_Fill)
		.VAlign(VAlign_Fill)
		[
			SAssignNew(CurtainBorder, SBorder)
			.BorderBackgroundColor(FLinearColor(0.02f, 0.04f, 0.07f, 0.0f))
			.Visibility(EVisibility::Collapsed)
		]

		// Top-left district + fog-mood pill
		+ SOverlay::Slot()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Top)
		.Padding(FMargin(16.0f, 14.0f))
		[
			SNew(SBorder)
			.Padding(FMargin(10.0f, 5.0f))
			.BorderBackgroundColor(FLinearColor(0.04f, 0.07f, 0.11f, 0.78f))
			[
				SAssignNew(DistrictText, STextBlock)
				.ColorAndOpacity(FLinearColor(0.75f, 0.90f, 1.0f, 1.0f))
				.Text(FText::FromString(TEXT("D01 | calm_mist")))
			]
		]

		// Top-center T_m countdown bar (visible only while active)
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Top)
		.Padding(FMargin(0.0f, 14.0f))
		[
			SAssignNew(DeadlineBox, SBorder)
			.Visibility(EVisibility::Collapsed)
			.Padding(FMargin(14.0f, 6.0f))
			.BorderBackgroundColor(FLinearColor(0.18f, 0.09f, 0.03f, 0.88f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot()
				.AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 10.0f, 0.0f)
					[
						SAssignNew(DeadlineText, STextBlock)
						.ColorAndOpacity(FLinearColor(1.0f, 0.85f, 0.45f, 1.0f))
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SAssignNew(DeadlineBadge, STextBlock)
						.ColorAndOpacity(FLinearColor(0.45f, 0.95f, 1.0f, 1.0f))
					]
				]
				+ SVerticalBox::Slot()
				.AutoHeight()
				.Padding(0.0f, 4.0f, 0.0f, 0.0f)
				[
					SNew(SBox)
					.WidthOverride(260.0f)
					.HeightOverride(6.0f)
					[
						SAssignNew(DeadlineBar, SProgressBar)
						.Percent(1.0f)
						.FillColorAndOpacity(FLinearColor(0.95f, 0.62f, 0.14f, 1.0f))
					]
				]
			]
		]

		// Top-right lightweight toast banner
		+ SOverlay::Slot()
		.HAlign(HAlign_Right)
		.VAlign(VAlign_Top)
		.Padding(FMargin(16.0f, 14.0f))
		[
			SAssignNew(ToastBox, SBorder)
			.Visibility(EVisibility::Collapsed)
			.Padding(FMargin(12.0f, 6.0f))
			.BorderBackgroundColor(FLinearColor(0.06f, 0.16f, 0.24f, 0.90f))
			[
				SAssignNew(ToastText, STextBlock)
				.ColorAndOpacity(FLinearColor(0.85f, 0.96f, 1.0f, 1.0f))
			]
		]

		// Subtle center reticle dot
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SBox)
			.WidthOverride(4.0f)
			.HeightOverride(4.0f)
			[
				SNew(SBorder)
				.BorderBackgroundColor(FLinearColor(0.85f, 0.95f, 1.0f, 0.72f))
			]
		]

		// Bottom-left Stamina / Focus bars & Disguise / Alert pills
		+ SOverlay::Slot()
		.HAlign(HAlign_Left)
		.VAlign(VAlign_Bottom)
		.Padding(FMargin(16.0f, 0.0f, 0.0f, 18.0f))
		[
			SNew(SBorder)
			.Padding(FMargin(10.0f, 7.0f))
			.BorderBackgroundColor(FLinearColor(0.03f, 0.06f, 0.11f, 0.78f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 3.0f)
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 10.0f, 0.0f)
					[
						SAssignNew(AlertText, STextBlock)
						.ColorAndOpacity(FLinearColor(0.55f, 0.90f, 0.70f, 1.0f))
						.Text(FText::FromString(TEXT("UNAWARE")))
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SAssignNew(TagPillText, STextBlock)
						.ColorAndOpacity(FLinearColor(0.45f, 0.85f, 1.0f, 1.0f))
						.Text(FText::FromString(TEXT("")))
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 0.0f, 0.0f, 3.0f)
				[
					SNew(SBox).WidthOverride(180.0f).HeightOverride(5.0f)
					[
						SAssignNew(StaminaBar, SProgressBar)
						.Percent(1.0f)
						.FillColorAndOpacity(FLinearColor(0.32f, 0.85f, 0.56f, 1.0f))
					]
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SBox).WidthOverride(180.0f).HeightOverride(5.0f)
					[
						SAssignNew(FocusBar, SProgressBar)
						.Percent(1.0f)
						.FillColorAndOpacity(FLinearColor(0.30f, 0.75f, 1.0f, 1.0f))
					]
				]
			]
		]

		// Bottom-center contextual [E] prompt
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Bottom)
		.Padding(FMargin(0.0f, 0.0f, 0.0f, 108.0f))
		[
			SAssignNew(PromptBox, SBorder)
			.Visibility(EVisibility::Collapsed)
			.Padding(FMargin(14.0f, 7.0f))
			.BorderBackgroundColor(FLinearColor(0.04f, 0.10f, 0.16f, 0.88f))
			[
				SAssignNew(PromptText, STextBlock)
				.ColorAndOpacity(FLinearColor(0.92f, 0.98f, 1.0f, 1.0f))
			]
		]

		// Lower-third cutscene subtitle bar
		+ SOverlay::Slot()
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Bottom)
		.Padding(FMargin(24.0f, 0.0f, 24.0f, 34.0f))
		[
			SAssignNew(SubtitleBox, SBorder)
			.Visibility(EVisibility::Collapsed)
			.Padding(FMargin(18.0f, 10.0f))
			.BorderBackgroundColor(FLinearColor(0.02f, 0.04f, 0.07f, 0.88f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight()
				[
					SNew(SHorizontalBox)
					+ SHorizontalBox::Slot().AutoWidth().Padding(0.0f, 0.0f, 10.0f, 0.0f)
					[
						SAssignNew(SubtitleSpeaker, STextBlock)
						.ColorAndOpacity(FLinearColor(0.45f, 0.88f, 1.0f, 1.0f))
					]
					+ SHorizontalBox::Slot().AutoWidth()
					[
						SAssignNew(DuckBadge, STextBlock)
						.ColorAndOpacity(FLinearColor(0.98f, 0.78f, 0.25f, 1.0f))
					]
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0.0f, 4.0f, 0.0f, 0.0f)
				[
					SAssignNew(SubtitleBody, STextBlock)
					.ColorAndOpacity(FLinearColor(0.95f, 0.97f, 1.0f, 1.0f))
				]
			]
		]
	];
}

void SHalloramaGameplayHUD::SetDistrictBadge(const FString& Text)
{
	if (DistrictText.IsValid())
	{
		DistrictText->SetText(FText::FromString(Text));
	}
}

void SHalloramaGameplayHUD::SetInteractPrompt(const FString& Prompt)
{
	if (!PromptBox.IsValid() || !PromptText.IsValid()) return;
	if (Prompt.IsEmpty())
	{
		PromptBox->SetVisibility(EVisibility::Collapsed);
	}
	else
	{
		PromptText->SetText(FText::FromString(Prompt));
		PromptBox->SetVisibility(EVisibility::HitTestInvisible);
	}
}

void SHalloramaGameplayHUD::SetDeadlineDisplay(bool bVisible, const FString& Text, float ProgressFraction, const FString& BadgeText)
{
	if (!DeadlineBox.IsValid()) return;
	if (!bVisible)
	{
		DeadlineBox->SetVisibility(EVisibility::Collapsed);
		return;
	}
	DeadlineBox->SetVisibility(EVisibility::HitTestInvisible);
	if (DeadlineText.IsValid()) DeadlineText->SetText(FText::FromString(Text));
	if (DeadlineBadge.IsValid()) DeadlineBadge->SetText(FText::FromString(BadgeText));
	if (DeadlineBar.IsValid()) DeadlineBar->SetPercent(FMath::Clamp(ProgressFraction, 0.0f, 1.0f));
}

void SHalloramaGameplayHUD::SetSubtitleDisplay(bool bVisible, const FString& Speaker, const FString& Text, bool bAutoDuck)
{
	if (!SubtitleBox.IsValid()) return;
	if (!bVisible)
	{
		SubtitleBox->SetVisibility(EVisibility::Collapsed);
		return;
	}
	SubtitleBox->SetVisibility(EVisibility::HitTestInvisible);
	if (SubtitleSpeaker.IsValid()) SubtitleSpeaker->SetText(FText::FromString(Speaker));
	if (SubtitleBody.IsValid()) SubtitleBody->SetText(FText::FromString(Text));
	if (DuckBadge.IsValid()) DuckBadge->SetText(FText::FromString(bAutoDuck ? TEXT("[AUTO-DUCK]") : TEXT("")));
}

void SHalloramaGameplayHUD::SetToastMessage(const FString& Text)
{
	if (!ToastBox.IsValid() || !ToastText.IsValid()) return;
	if (Text.IsEmpty())
	{
		ToastBox->SetVisibility(EVisibility::Collapsed);
	}
	else
	{
		ToastText->SetText(FText::FromString(Text));
		ToastBox->SetVisibility(EVisibility::HitTestInvisible);
	}
}

void SHalloramaGameplayHUD::SetCurtainAlpha(float Alpha)
{
	if (!CurtainBorder.IsValid()) return;
	const float Clamped = FMath::Clamp(Alpha, 0.0f, 1.0f);
	if (Clamped <= 0.001f)
	{
		CurtainBorder->SetVisibility(EVisibility::Collapsed);
	}
	else
	{
		CurtainBorder->SetBorderBackgroundColor(FLinearColor(0.02f, 0.04f, 0.07f, Clamped));
		CurtainBorder->SetVisibility(EVisibility::HitTestInvisible);
	}
}

void SHalloramaGameplayHUD::SetResourceBars(float StaminaFrac, float FocusFrac)
{
	if (StaminaBar.IsValid()) StaminaBar->SetPercent(FMath::Clamp(StaminaFrac, 0.0f, 1.0f));
	if (FocusBar.IsValid()) FocusBar->SetPercent(FMath::Clamp(FocusFrac, 0.0f, 1.0f));
}

void SHalloramaGameplayHUD::SetAlertStatus(const FString& InAlertText)
{
	if (AlertText.IsValid()) AlertText->SetText(FText::FromString(InAlertText));
}

void SHalloramaGameplayHUD::SetActiveTagPill(const FString& InTagText)
{
	if (TagPillText.IsValid()) TagPillText->SetText(FText::FromString(InTagText));
}
