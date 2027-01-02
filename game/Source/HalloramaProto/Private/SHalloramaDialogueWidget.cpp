#include "SHalloramaDialogueWidget.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"
#include "Styling/CoreStyle.h"

void SHalloramaDialogueWidget::Construct(const FArguments& InArgs)
{
	OnChoiceSelected = InArgs._OnChoiceSelected;

	ChildSlot
	.HAlign(HAlign_Center)
	.VAlign(VAlign_Bottom)
	.Padding(FMargin(0.0f, 0.0f, 0.0f, 48.0f))
	[
		SNew(SBox)
		.WidthOverride(680.0f)
		[
			SNew(SBorder)
			.BorderBackgroundColor(FLinearColor(0.03f, 0.06f, 0.11f, 0.92f))
			.Padding(FMargin(18.0f, 14.0f))
			[
				SNew(SVerticalBox)
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 4)
				[
					SAssignNew(SpeakerText, STextBlock)
					.ColorAndOpacity(FSlateColor(FLinearColor(0.35f, 0.85f, 1.0f, 1.0f)))
				]
				+ SVerticalBox::Slot().AutoHeight().Padding(0, 0, 0, 10)
				[
					SAssignNew(BodyText, STextBlock)
					.AutoWrapText(true)
					.ColorAndOpacity(FSlateColor(FLinearColor(0.92f, 0.95f, 0.98f, 1.0f)))
				]
				+ SVerticalBox::Slot().AutoHeight()
				[
					SAssignNew(ChoicesBox, SVerticalBox)
				]
			]
		]
	];

	SetVisibility(EVisibility::Collapsed);
}

void SHalloramaDialogueWidget::UpdateView(bool bVisible, const FHalloramaDialogueViewModel& View)
{
	if (!bVisible)
	{
		SetVisibility(EVisibility::Collapsed);
		return;
	}
	SetVisibility(EVisibility::SelfHitTestInvisible);
	if (SpeakerText.IsValid())
	{
		SpeakerText->SetText(FText::FromString(View.Speaker.ToUpper()));
	}
	if (BodyText.IsValid())
	{
		BodyText->SetText(FText::FromString(View.Text));
	}
	if (ChoicesBox.IsValid())
	{
		ChoicesBox->ClearChildren();
		for (int32 i = 0; i < View.Choices.Num(); ++i)
		{
			const FHalloramaDialogueChoiceView& C = View.Choices[i];
			const FString LabelText = C.bUnlocked
				? FString::Printf(TEXT("[%d] %s"), i + 1, *C.Label)
				: FString::Printf(TEXT("[%d] %s (%s)"), i + 1, *C.Label, *C.LockedReason);
			const int32 Idx = i;
			ChoicesBox->AddSlot()
			.AutoHeight()
			.Padding(0, 2)
			[
				SNew(SButton)
				.IsEnabled(C.bUnlocked)
				.OnClicked_Lambda([this, Idx]() -> FReply {
					OnChoiceSelected.ExecuteIfBound(Idx);
					return FReply::Handled();
				})
				[
					SNew(STextBlock)
					.Text(FText::FromString(LabelText))
					.ColorAndOpacity(FSlateColor(C.bUnlocked ? FLinearColor::White : FLinearColor(0.55f, 0.58f, 0.65f, 1.0f)))
				]
			];
		}
	}
}
