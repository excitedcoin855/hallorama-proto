#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "HalloramaTypes.h"

class SEditableTextBox;
class STextBlock;
class UHalloramaWorldStateSubsystem;
class UHalloramaSaveSubsystem;
class UHalloramaFogControllerComponent;

/**
 * Lightweight C++ Slate overlay toggled with F1 (no UMG .uasset required).
 * Refreshes strictly on dirty-flag events and command submission.
 */
class HALLORAMAPROTO_API SHalloramaDevBar : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SHalloramaDevBar) {}
		SLATE_ARGUMENT(UHalloramaWorldStateSubsystem*, WorldState)
		SLATE_ARGUMENT(UHalloramaSaveSubsystem*, SaveSubsystem)
		SLATE_ARGUMENT(UHalloramaFogControllerComponent*, FogController)
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs);
	void RefreshStatus();
	void FocusInput();

private:
	void OnCommandCommitted(const FText& Text, ETextCommit::Type CommitType);

	TWeakObjectPtr<UHalloramaWorldStateSubsystem> WorldStatePtr;
	TWeakObjectPtr<UHalloramaSaveSubsystem> SaveSubsystemPtr;
	TWeakObjectPtr<UHalloramaFogControllerComponent> FogControllerPtr;

	TSharedPtr<STextBlock> StatusText;
	TSharedPtr<STextBlock> OutputText;
	TSharedPtr<SEditableTextBox> InputBox;
};
