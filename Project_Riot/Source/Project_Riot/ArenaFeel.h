#pragma once

#include "CoreMinimal.h"
#include "ArenaStats.h"
#include "Subsystems/WorldSubsystem.h"
#include "ArenaFeel.generated.h"

class AArenaEnemy;
class AArenaPlayerPawn;
class AHUD;
class UTexture2D;

// Which combat effects are switched on. Each has a console variable, riot.Feel.<name>,
// and riot.Feel turns the whole set on or off (also a pause-menu button).
namespace ArenaFeel
{
	bool IsOn();
	void SetOn(bool bOn);
	bool Flash();
	bool Knockback();
	bool Squash();
	// Health bars hold the slice just lost before it drains.
	bool BarChip();
	// How much bigger to draw the hero's bar, this many seconds after a hit. 1 is normal.
	float BarPopScale(double Age);

	// One squash that springs back with a single wobble. Age is seconds since the hit.
	// Returns how much wider (and shorter) to draw the body: 0 is its normal shape.
	float SquashAmount(double Age, float Strength);
}

// Combat feedback, built from the free prompts at game-feel-prompts.pages.dev. The set and
// number each effect comes from are noted beside its settings in ArenaFeel.cpp.
// It changes how fights read, plus knockback, which moves enemies. Damage is untouched.
// Particles are drawn on the HUD canvas, so no new art or Blueprints are needed.
UCLASS()
class PROJECT_RIOT_API UArenaFeel : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	static UArenaFeel* Get(const UObject* WorldContext);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override;

	// Direction is where the weapon was travelling (zero if it has none). Source is the spell.
	void OnEnemyHit(AArenaEnemy& Enemy, float Damage, EDamageType Type, const FVector& Direction, const UObject* Source, bool bKilled);
	void OnEnemyKilled(const AArenaEnemy& Enemy, int32 KillsInCombo, bool bLastOfWave);
	void OnHeroHurt(const AArenaPlayerPawn& Hero, float Damage);
	void OnSpecialWindUp(const FVector& Center, float Seconds);
	void OnArrowMoved(const FVector& From, const FVector& To);

	// Called by the HUD, under the health bars.
	void Draw(AHUD& HUD, float Width, float Height) const;

protected:
	virtual bool DoesSupportWorldType(const EWorldType::Type WorldType) const override;

private:
	// A square, or a piece of a sprite if it has a texture, that glides from Start by Travel.
	struct FBit
	{
		FVector Start = FVector::ZeroVector;
		FVector Travel = FVector::ZeroVector;
		float Age = 0.f;  // negative while it waits its turn
		float Life = 0.4f;
		float Size = 6.f;
		float EndSize = 6.f;
		FLinearColor Color = FLinearColor::White;
		bool bSpeedsUp = false;  // eases in (pulled) instead of out (thrown)
		// Sprite pieces only.
		TWeakObjectPtr<UTexture2D> Texture;
		FVector2D Uv = FVector2D::ZeroVector;
		float HoldBlack = 0.f;
		float Spin = 0.f;
	};

	struct FStreak
	{
		FVector From = FVector::ZeroVector;
		FVector To = FVector::ZeroVector;
		float Age = 0.f;
	};

	struct FNumber
	{
		FVector Where = FVector::ZeroVector;
		int32 Amount = 0;
		float Age = 0.f;
		bool bHero = false;  // red, for damage the hero took
	};

	struct FRing
	{
		FVector Center = FVector::ZeroVector;
		float Age = 0.f;
	};

	double Now() const;
	void Freeze(double Seconds);
	void UpdateTimeDilation();
	void UpdateCamera();
	void DrawHypeMeter(AHUD& HUD, float Width, float Height) const;
	static void DrawScreenEdge(AHUD& HUD, float Width, float Height, float Opacity);

	TArray<FBit> Bits;
	TArray<FStreak> Streaks;
	TArray<FNumber> Numbers;
	TArray<FRing> Rings;

	// Hits landed without a long gap. Game seconds, so a freeze doesn't eat into it.
	int32 HitCombo = 0;
	double LastHitAt = -1.0;

	// Clocks below are real seconds, so they run on while the game is frozen.
	double FrozenUntil = -1.0;
	double SlowUntil = -1.0;
	double SlowStartedAt = -1.0;
	double NudgedAt = -1.0;
	double ShakenAt = -1.0;
	double HurtAt = -1.0;
	FVector NudgeDirection = FVector::ZeroVector;
	float ShakeSize = 0.f;
	float AppliedDilation = 1.f;
	TWeakObjectPtr<const UObject> LastFreezeSource;
};
