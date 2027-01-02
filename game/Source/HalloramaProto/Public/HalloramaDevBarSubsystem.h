#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "HalloramaTypes.h"
#include "HalloramaFogControllerComponent.h"
#include "HalloramaDevBarSubsystem.generated.h"

class SHalloramaDevBar;
class FHalloramaDevBarInputProcessor;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnHalloramaDevBarVisibilityChanged, bool /*bVisible*/);

/**
 * Hosts the F1 Dev State Bar Slate overlay during PIE/Standalone gameplay.
 * No-ops cleanly under headless `-NullRHI` commandlet / automation runs.
 */
UCLASS()
class HALLORAMAPROTO_API UHalloramaDevBarSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	void ToggleDevBar();
	bool IsDevBarVisible() const { return bIsVisible; }

	UHalloramaFogControllerComponent* GetFogController() const { return FogController.Get(); }

	FOnHalloramaDevBarVisibilityChanged OnDevBarVisibilityChanged;

private:
	void EnsureWidgetCreated();
	void HandleStateEvent(FName VarKey, uint8 OldValue, uint8 NewValue, const FString& Reason);
	void HandleFogEvent(EHalloramaFogMood NewMood, bool bIsManual);

	UPROPERTY(Transient)
	TObjectPtr<AActor> RuntimeHostActor;

	UPROPERTY(Transient)
	TObjectPtr<UHalloramaFogControllerComponent> FogController;

	TSharedPtr<SHalloramaDevBar> DevBarWidget;
	TSharedPtr<FHalloramaDevBarInputProcessor> InputProcessor;
	FDelegateHandle AnyVarHandle;
	FDelegateHandle FogHandle;
	bool bIsVisible = false;
};
