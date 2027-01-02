#include "HalloramaFluidTraversalComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

UHalloramaFluidTraversalComponent::UHalloramaFluidTraversalComponent()
{
	PrimaryComponentTick.bCanEverTick = false;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UHalloramaFluidTraversalComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	if (UWorld* W = GetWorld())
	{
		W->GetTimerManager().ClearTimer(HitstopTimerHandle);
		W->GetTimerManager().ClearTimer(DashTimerHandle);
	}
	Super::EndPlay(EndPlayReason);
}

void UHalloramaFluidTraversalComponent::NotifyLeftGround(double NowSec)
{
	LastLeftGroundSec = NowSec;
}

bool UHalloramaFluidTraversalComponent::CanCoyoteJump(double NowSec) const
{
	return (NowSec - LastLeftGroundSec) >= 0.0 && (NowSec - LastLeftGroundSec) <= CoyoteWindowSec;
}

void UHalloramaFluidTraversalComponent::ClearCoyoteWindow()
{
	LastLeftGroundSec = -1000.0;
}

void UHalloramaFluidTraversalComponent::BufferAction(FName ActionName, double NowSec)
{
	if (!ActionName.IsNone())
	{
		BufferedActions.Add(ActionName, NowSec);
	}
}

bool UHalloramaFluidTraversalComponent::HasBufferedAction(FName ActionName, double NowSec) const
{
	const double* Timestamp = BufferedActions.Find(ActionName);
	return Timestamp && (NowSec - *Timestamp) >= 0.0 && (NowSec - *Timestamp) <= InputBufferWindowSec;
}

bool UHalloramaFluidTraversalComponent::ConsumeBufferedAction(FName ActionName, double NowSec)
{
	const bool bValid = HasBufferedAction(ActionName, NowSec);
	BufferedActions.Remove(ActionName);
	return bValid;
}

bool UHalloramaFluidTraversalComponent::TryStartSlide()
{
	if (bIsSliding)
	{
		return false;
	}
	ACharacter* Char = Cast<ACharacter>(GetOwner());
	UCharacterMovementComponent* CMC = Char ? Char->GetCharacterMovement() : nullptr;
	if (!CMC)
	{
		return false;
	}
	SavedMaxWalkSpeed = CMC->MaxWalkSpeed;
	CMC->MaxWalkSpeed = SavedMaxWalkSpeed * SlideSpeedMultiplier;
	const FVector Forward = Char->GetActorForwardVector();
	Char->LaunchCharacter(Forward * (SavedMaxWalkSpeed * 0.55f), false, false);
	bIsSliding = true;
	OnTraversalFeedback.Broadcast(TEXT("slide_fov_kick"), 1.0f);
	return true;
}

void UHalloramaFluidTraversalComponent::StopSlide()
{
	if (!bIsSliding)
	{
		return;
	}
	bIsSliding = false;
	if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
	{
		if (UCharacterMovementComponent* CMC = Char->GetCharacterMovement())
		{
			CMC->MaxWalkSpeed = SavedMaxWalkSpeed;
		}
	}
	OnTraversalFeedback.Broadcast(TEXT("slide_end"), 0.0f);
}

bool UHalloramaFluidTraversalComponent::ExecuteDashImpulse(const FVector& Direction, float Distance, float DurationSec)
{
	if (Distance <= 0.0f || DurationSec <= 0.0f)
	{
		return false;
	}
	FVector Dir = Direction.GetSafeNormal();
	if (Dir.IsNearlyZero())
	{
		if (const AActor* Owner = GetOwner())
		{
			Dir = Owner->GetActorForwardVector();
		}
		else
		{
			Dir = FVector::ForwardVector;
		}
	}
	bIsDashing = true;
	const float Speed = Distance / FMath::Max(0.05f, DurationSec);
	if (ACharacter* Char = Cast<ACharacter>(GetOwner()))
	{
		Char->LaunchCharacter(Dir * Speed, true, false);
	}
	if (UWorld* W = GetWorld())
	{
		if (!IsRunningCommandlet() && GEngine && GEngine->GameViewport != nullptr)
		{
			W->GetTimerManager().SetTimer(DashTimerHandle, this, &UHalloramaFluidTraversalComponent::EndDashState, DurationSec, false);
		}
	}
	OnTraversalFeedback.Broadcast(TEXT("dash_fov_kick"), FMath::Clamp(Distance / 600.0f, 0.25f, 1.5f));
	return true;
}

void UHalloramaFluidTraversalComponent::EndDashState()
{
	bIsDashing = false;
	OnTraversalFeedback.Broadcast(TEXT("dash_end"), 0.0f);
}

bool UHalloramaFluidTraversalComponent::TryMantleCheck(FVector& OutLedgeTop) const
{
	const AActor* Owner = GetOwner();
	const UWorld* W = GetWorld();
	if (!Owner || !W)
	{
		return false;
	}
	const FVector Start = Owner->GetActorLocation() + FVector(0, 0, 20.0f);
	const FVector Forward = Owner->GetActorForwardVector() * MantleForwardProbe;
	FHitResult WallHit;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(HalloramaMantle), false, Owner);
	if (!W->LineTraceSingleByChannel(WallHit, Start, Start + Forward, ECC_Visibility, Params))
	{
		return false;
	}
	const FVector DownStart = WallHit.ImpactPoint + Owner->GetActorForwardVector() * 35.0f + FVector(0, 0, MantleMaxHeight);
	const FVector DownEnd = DownStart - FVector(0, 0, MantleMaxHeight + 20.0f);
	FHitResult TopHit;
	if (!W->LineTraceSingleByChannel(TopHit, DownStart, DownEnd, ECC_Visibility, Params))
	{
		return false;
	}
	if (TopHit.ImpactNormal.Z < 0.65f)
	{
		return false;
	}
	OutLedgeTop = TopHit.ImpactPoint + FVector(0, 0, 90.0f);
	return true;
}

void UHalloramaFluidTraversalComponent::TriggerHitstop(float DurationSec)
{
	if (IsRunningCommandlet() || IsRunningDedicatedServer() || !GEngine || !GEngine->GameViewport)
	{
		OnTraversalFeedback.Broadcast(TEXT("hitstop_trace"), DurationSec);
		return;
	}
	if (UWorld* W = GetWorld())
	{
		UGameplayStatics::SetGlobalTimeDilation(W, 0.12f);
		W->GetTimerManager().SetTimer(HitstopTimerHandle, this, &UHalloramaFluidTraversalComponent::EndHitstop, FMath::Max(0.01f, DurationSec * 0.12f), false);
		OnTraversalFeedback.Broadcast(TEXT("hitstop"), DurationSec);
	}
}

void UHalloramaFluidTraversalComponent::EndHitstop()
{
	if (UWorld* W = GetWorld())
	{
		UGameplayStatics::SetGlobalTimeDilation(W, 1.0f);
	}
}
