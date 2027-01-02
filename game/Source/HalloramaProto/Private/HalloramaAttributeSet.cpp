#include "HalloramaAttributeSet.h"

UHalloramaAttributeSet::UHalloramaAttributeSet()
{
	InitHealth(100.0f);
	InitMaxHealth(100.0f);
	InitStamina(100.0f);
	InitMaxStamina(100.0f);
	InitFocus(100.0f);
	InitMaxFocus(100.0f);
	InitNoiseLevel(0.2f);
	InitVisibility(1.0f);
}

void UHalloramaAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetHealthAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxHealth());
	}
	else if (Attribute == GetStaminaAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxStamina());
	}
	else if (Attribute == GetFocusAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxFocus());
	}
	else if (Attribute == GetNoiseLevelAttribute() || Attribute == GetVisibilityAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, 1.0f);
	}
}

void UHalloramaAttributeSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);

	if (!FMath::IsNearlyEqual(OldValue, NewValue) &&
		(Attribute == GetStaminaAttribute() || Attribute == GetMaxStaminaAttribute() ||
		 Attribute == GetFocusAttribute() || Attribute == GetMaxFocusAttribute()))
	{
		OnResourceSnapshotChanged.Broadcast(GetStamina(), GetMaxStamina(), GetFocus(), GetMaxFocus());
	}
}
