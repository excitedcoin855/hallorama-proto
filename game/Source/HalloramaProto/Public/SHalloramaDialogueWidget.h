#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "HalloramaDialogueSubsystem.h"

class SVerticalBox;
class STextBlock;

/**
 * Pure C++ Slate interactive Dialogue Wheel (zero UMG .uasset bloat, zero Tick polling).
 * Supports keyboard 1-4 selection and clickable choice buttons with unmet-requirement hints.
 */
class HALLORAMAPROTO_API SHalloramaDialogueWidget : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SHalloramaDialogueWidget) {}
		SLATE_EVENT(FOnHalloramaDialogueChoiceClicked, OnChoiceSelected)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void UpdateView(bool bVisible, const FHalloramaDialogueViewModel& View);

private:
	FOnHalloramaDialogueChoiceClicked OnChoiceSelected;
	TSharedPtr<STextBlock> SpeakerText;
	TSharedPtr<STextBlock> BodyText;
	TSharedPtr<SVerticalBox> ChoicesBox;
};
