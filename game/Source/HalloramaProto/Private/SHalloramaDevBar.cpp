#include "SHalloramaDevBar.h"
#include "HalloramaWorldStateSubsystem.h"
#include "HalloramaSaveSubsystem.h"
#include "HalloramaFogControllerComponent.h"
#include "HalloramaDevCommandRouter.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"
#include "Framework/Application/SlateApplication.h"

void SHalloramaDevBar::Construct(const FArguments& InArgs)
{
	WorldStatePtr = InArgs._WorldState;
	SaveSubsystemPtr = InArgs._SaveSubsystem;
	FogControllerPtr = InArgs._FogController;

	ChildSlot
	.VAlign(VAlign_Top)
	.HAlign(HAlign_Fill)
	[
		SNew(SBorder)
		.Padding(FMargin(10.0f, 6.0f))
		.BorderBackgroundColor(FLinearColor(0.03f, 0.05f, 0.08f, 0.88f))
		[
			SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SAssignNew(StatusText, STextBlock)
				.ColorAndOpacity(FLinearColor(0.75f, 0.9f, 1.0f, 1.0f))
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			.Padding(0.0f, 4.0f, 0.0f, 2.0f)
			[
				SAssignNew(InputBox, SEditableTextBox)
				.HintText(FText::FromString(TEXT("Hallorama F1 Bar: AB=2, LA=1, SV=2 | fog storm_amber | fog auto | quicksave | quickload 0")))
				.OnTextCommitted(this, &SHalloramaDevBar::OnCommandCommitted)
			]
			+ SVerticalBox::Slot()
			.AutoHeight()
			[
				SAssignNew(OutputText, STextBlock)
				.ColorAndOpacity(FLinearColor(0.95f, 0.88f, 0.55f, 1.0f))
				.Text(FText::FromString(TEXT("Ready.")))
			]
		]
	];

	RefreshStatus();
}

void SHalloramaDevBar::RefreshStatus()
{
	if (!StatusText.IsValid())
	{
		return;
	}
	UHalloramaWorldStateSubsystem* WS = WorldStatePtr.Get();
	UHalloramaSaveSubsystem* SS = SaveSubsystemPtr.Get();
	UHalloramaFogControllerComponent* FC = FogControllerPtr.Get();

	const FString Delta = WS ? WS->FormatDeltaSummary() : TEXT("n/a");
	const FString Dist = SS ? SS->GetCurrentDistrictId() : TEXT("D01");
	const FString Fog = FC
		? FString::Printf(TEXT("%s%s"), *HalloramaStringUtil::FogMoodToString(FC->GetEffectiveFogMood()), FC->IsManualOverrideActive() ? TEXT("(manual)") : TEXT("(auto)"))
		: (SS ? HalloramaStringUtil::FogMoodToString(SS->GetCurrentFogMood()) : TEXT("n/a"));
	const int32 Slot = SS ? SS->GetNextRingSlot() : 0;
	const FString LastId = (SS && !SS->GetLastSaveId().IsEmpty()) ? SS->GetLastSaveId() : TEXT("null");

	StatusText->SetText(FText::FromString(FString::Printf(
		TEXT("[F1] %s | fog=%s | %s | next_slot=%d | last=%s"),
		*Dist, *Fog, *Delta, Slot, *LastId
	)));
}

void SHalloramaDevBar::FocusInput()
{
	if (InputBox.IsValid() && FSlateApplication::IsInitialized())
	{
		FSlateApplication::Get().SetKeyboardFocus(InputBox, EFocusCause::SetDirectly);
	}
}

void SHalloramaDevBar::OnCommandCommitted(const FText& Text, ETextCommit::Type CommitType)
{
	if (CommitType != ETextCommit::OnEnter)
	{
		return;
	}
	const FString Cmd = Text.ToString();
	FString OutMsg;
	FHalloramaDevCommandRouter::Execute(
		Cmd,
		WorldStatePtr.Get(),
		SaveSubsystemPtr.Get(),
		FogControllerPtr.Get(),
		OutMsg
	);
	if (OutputText.IsValid())
	{
		OutputText->SetText(FText::FromString(OutMsg));
	}
	if (InputBox.IsValid())
	{
		InputBox->SetText(FText::GetEmpty());
	}
	RefreshStatus();
}
