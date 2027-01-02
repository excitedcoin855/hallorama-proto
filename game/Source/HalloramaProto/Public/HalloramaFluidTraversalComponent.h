#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "TimerManager.h"
#include "HalloramaFluidTraversalComponent.generated.h"

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnHalloramaTraversalFeedback, FName /*EventKind*/, float /*Intensity*/);

/**
 * Mover-semantics-compatible heavy 3D fluidity component over UCharacterMovementComponent
 * (zero Tick polling; keeps Experimental/Mover disabled for Game-target stability).
 *
 * Provides coyote time (110ms), input buffering (140ms), momentum-preserving sprint-slide,
 * blink/dash impulse, vertical mantle / ledge-forgiveness, and live-only hitstop/FOV kick hooks.
 */
UCLASS(ClassGroup = (Hallorama), meta = (BlueprintSpawnableComponent))
class HALLORAMAPROTO_API UHalloramaFluidTraversalComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UHalloramaFluidTraversalComponent();

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Fluidity")
	double CoyoteWindowSec = 0.11;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Fluidity")
	double InputBufferWindowSec = 0.14;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Fluidity")
	float SlideSpeedMultiplier = 1.35f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Fluidity")
	float MantleMaxHeight = 140.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Hallorama|Fluidity")
	float MantleForwardProbe = 90.0f;

	void NotifyLeftGround(double NowSec);
	bool CanCoyoteJump(double NowSec) const;
	void ClearCoyoteWindow();

	void BufferAction(FName ActionName, double NowSec);
	bool HasBufferedAction(FName ActionName, double NowSec) const;
	bool ConsumeBufferedAction(FName ActionName, double NowSec);

	bool TryStartSlide();
	void StopSlide();
	bool IsSliding() const { return bIsSliding; }

	bool ExecuteDashImpulse(const FVector& Direction, float Distance, float DurationSec = 0.18f);
	bool TryMantleCheck(FVector& OutLedgeTop) const;
	void TriggerHitstop(float DurationSec = 0.045f);

	FOnHalloramaTraversalFeedback OnTraversalFeedback;

protected:
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	void EndHitstop();
	void EndDashState();

	double LastLeftGroundSec = -1000.0;
	TMap<FName, double> BufferedActions;
	bool bIsSliding = false;
	bool bIsDashing = false;
	float SavedMaxWalkSpeed = 480.0f;
	FTimerHandle HitstopTimerHandle;
	FTimerHandle DashTimerHandle;
};
