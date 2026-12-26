#include "ArenaFeel.h"

#include "ArenaArrow.h"
#include "ArenaArt.h"
#include "ArenaEnemy.h"
#include "ArenaPlayerPawn.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "HAL/IConsoleManager.h"
#include "HealthComponent.h"
#include "Kismet/GameplayStatics.h"
#include "PaperSprite.h"

namespace
{
	TAutoConsoleVariable<bool> CVarFeel(TEXT("riot.Feel"), true, TEXT("All combat feel effects."));
	TAutoConsoleVariable<bool> CVarHitStop(TEXT("riot.Feel.HitStop"), true, TEXT("Freeze on the first hit of each attack."));
	TAutoConsoleVariable<bool> CVarFlash(TEXT("riot.Feel.Flash"), true, TEXT("Hit enemies turn pure white."));
	TAutoConsoleVariable<bool> CVarKnockback(TEXT("riot.Feel.Knockback"), true, TEXT("Hits push enemies, with dust."));
	TAutoConsoleVariable<bool> CVarSquash(TEXT("riot.Feel.Squash"), false, TEXT("Hit bodies squash and spring back."));
	TAutoConsoleVariable<bool> CVarSparks(TEXT("riot.Feel.Sparks"), true, TEXT("Sparks fly out of the far side of a hit."));
	TAutoConsoleVariable<bool> CVarCamera(TEXT("riot.Feel.Camera"), true, TEXT("The camera nudges toward a hit."));
	TAutoConsoleVariable<bool> CVarNumbers(TEXT("riot.Feel.Numbers"), true, TEXT("Damage numbers."));
	TAutoConsoleVariable<bool> CVarShatter(TEXT("riot.Feel.Shatter"), true, TEXT("Dead enemies turn black and shatter."));
	TAutoConsoleVariable<bool> CVarComboShake(TEXT("riot.Feel.ComboShake"), true, TEXT("Combo kills shake the screen, more for each kill."));
	TAutoConsoleVariable<bool> CVarSlowMo(TEXT("riot.Feel.SlowMo"), true, TEXT("Slow motion on a wave's last kill."));
	TAutoConsoleVariable<bool> CVarGather(TEXT("riot.Feel.Gather"), true, TEXT("Sparks gather while Nikki winds up her Q."));
	TAutoConsoleVariable<bool> CVarArrowTrail(TEXT("riot.Feel.ArrowTrail"), true, TEXT("Carl's arrows leave a streak."));
	TAutoConsoleVariable<bool> CVarHurt(TEXT("riot.Feel.Hurt"), true, TEXT("Freeze and red screen edges when the hero is hit."));

	TAutoConsoleVariable<bool> CVarRing(TEXT("riot.Feel.Ring"), true, TEXT("A gold ring bursts from each hit."));
	TAutoConsoleVariable<bool> CVarHype(TEXT("riot.Feel.HypeMeter"), false, TEXT("Hit combo count with a 12-block meter."));
	TAutoConsoleVariable<bool> CVarLowHealth(TEXT("riot.Feel.LowHealth"), true, TEXT("Red edges pulse under 25% health."));
	TAutoConsoleVariable<bool> CVarBarChip(TEXT("riot.Feel.BarChip"), true, TEXT("Health bars hold the lost slice, then drain it."));

	TAutoConsoleVariable<bool> CVarBarPop(TEXT("riot.Feel.BarPop"), true, TEXT("The hero's health bar pops bigger when hit."));

	bool Enabled(const TAutoConsoleVariable<bool>& Effect)
	{
		return CVarFeel.GetValueOnGameThread() && Effect.GetValueOnGameThread();
	}

	// The prompts give sizes in screen pixels. The camera shows 1280 units across, so one
	// prompt pixel is one world unit here.

	// Top-Down Slash 1, #3 Hit Stop + Flash: "Freeze 100ms on contact with the enemy pure white".
	constexpr double FlailFreeze = 0.1;
	// Top-Down Arrow Shot 1, #3 Hit Stop + Impact Flash: "Freeze 90ms on impact".
	constexpr double ArrowFreeze = 0.09;
	constexpr float FrozenDilation = 0.01f;
	// Not from a prompt: a volley or a pierce must not chain freezes into a stutter.
	constexpr double FreezeCooldown = 0.15;

	// Top-Down Slash 1, #2 Knockback + Dust: "60px in 220ms with 6 dust puffs behind it".
	constexpr float FlailKnock = 60.f;
	constexpr int32 DustPuffs = 6;
	// Projectile Impact 1, #2 Knockback: "pushed back 28px".
	constexpr float ArrowKnock = 28.f;
	// Area Attack 1, #5 Knockback Scatter: "fly 90px outward".
	constexpr float BurstKnock = 90.f;

	// Top-Down Thrust 1, #2 Exit Spark Burst: "10 sparks out of the back in a 60 degree cone, flying 30-100px in 0.4s".
	constexpr int32 ExitSparks = 10;
	constexpr float ExitConeDegrees = 60.f;

	// Top-Down Slash 1, #4 Camera Nudge: "22px toward the swing and zoom 6%; back in 250ms".
	constexpr float NudgeDistance = 22.f;
	constexpr float NudgeZoom = 0.06f;
	constexpr double NudgeSeconds = 0.25;
	constexpr double NudgeOutSeconds = 0.05;

	// Health Bar 2, #1 Chip + Number: "a gold -25 hold 0.3s, then drain and float up".
	// The 24px rise is from Top-Down Slash 1, #6.
	constexpr float NumberHold = 0.3f;
	constexpr float NumberRise = 24.f;
	constexpr float NumberLife = 0.75f;

	// Hit Feedback 3, #2 Impact Ring: "a gold pixel ring bursts from the hit, 12px to 64px in 0.22s".
	constexpr float RingStart = 12.f;
	constexpr float RingEnd = 64.f;
	constexpr float RingLife = 0.22f;
	constexpr int32 RingPixels = 28;

	// Combo Counter 3, #4 Hype Meter: "a 12-block meter fills one block per hit, mint to gold to orange".
	constexpr int32 HypeBlocks = 12;
	// Ours: a full flail throw and return takes over a second, so the combo has to outlast it.
	constexpr double ComboSeconds = 2.5;

	// Low Health 1, #1 Red Vignette Pulse: "under 25% HP, pulse from 22% to 60% per beat".
	constexpr float LowHealth = 0.25f;
	constexpr float PulseLow = 0.22f;
	constexpr float PulseHigh = 0.6f;
	// "Twice a second", from #2 in the same set.
	constexpr double BeatsPerSecond = 2.0;

	// Top-Down Finisher 1, #2 Shadow Shatter: "black for 80ms, then shatter it into 9 flying chunks".
	constexpr float ShatterBlack = 0.08f;
	constexpr int32 ChunksPerSide = 3;

	// Top-Down Finisher 1, #1 Slow-Mo Zoom: "Slow time to 50% for 350ms and zoom in 10%".
	constexpr float SlowDilation = 0.5f;
	constexpr double SlowSeconds = 0.35;
	constexpr float SlowZoom = 0.1f;

	// Swarm Defeat 1, #6 Shake by Count: "shakes 2px per kill for 0.3s". The cap is ours.
	constexpr float ShakePerKill = 2.f;
	constexpr float MaxShake = 14.f;
	constexpr double ShakeSeconds = 0.3;

	// Charge Attack 1, #2 Particle Gather: "12 gold sparks are pulled into the sword tip from 90px".
	constexpr int32 GatherSparks = 12;
	constexpr float GatherRadius = 90.f;

	// Top-Down Arrow Shot 1, #2 Arrow Trail Streak: "gold-to-orange streak behind the arrow; fade it in 120ms".
	constexpr float StreakLife = 0.12f;

	// Taking Damage 2, #3 Hit Stop + Squash: "Freeze both 0.1s with a 2px jitter".
	constexpr double HurtFreeze = 0.1;
	constexpr float HurtJitter = 2.f;
	// Taking Damage 1, #3 Red Vignette: "Flash 4 red pixel bands around the screen edge, fading over 0.5s".
	constexpr int32 HurtBands = 4;
	constexpr double HurtSeconds = 0.5;

	// Top-Down Slash 2, #5 Squash + Spring: "then spring back with one wobble".
	constexpr double SquashSeconds = 0.3;

	const FLinearColor SparkGold(1.f, 0.75f, 0.2f);
	const FLinearColor SparkOrange(1.f, 0.4f, 0.1f);
	const FLinearColor Dust(0.62f, 0.56f, 0.5f, 0.8f);
	const FLinearColor HurtRed(0.85f, 0.05f, 0.08f);
	const FLinearColor Mint(0.25f, 0.9f, 0.6f);

	FVector OnPlane(float Radians)
	{
		return FVector(FMath::Cos(Radians), 0.0, FMath::Sin(Radians));
	}

	float EaseOut(float Alpha)
	{
		return 1.f - FMath::Square(1.f - Alpha);
	}
}

namespace ArenaFeel
{
	bool IsOn() { return CVarFeel.GetValueOnGameThread(); }
	void SetOn(bool bOn) { CVarFeel->Set(bOn, ECVF_SetByConsole); }
	bool Flash() { return Enabled(CVarFlash); }
	bool Knockback() { return Enabled(CVarKnockback); }
	bool Squash() { return Enabled(CVarSquash); }
	bool BarChip() { return Enabled(CVarBarChip); }

	float BarPopScale(double Age)
	{
		// Health Bar 2, #5 Bar Pop: "The whole bar pops to 120%, holds 0.3s, springs back".
		constexpr double HoldSeconds = 0.3;
		constexpr double SpringSeconds = 0.3;
		if (!Enabled(CVarBarPop) || Age < 0.0 || Age >= HoldSeconds + SpringSeconds)
		{
			return 1.f;
		}
		const float Spring = FMath::Max(0.f, float((Age - HoldSeconds) / SpringSeconds));
		return 1.f + 0.2f * (1.f - Spring) * FMath::Cos(Spring * UE_TWO_PI);
	}

	float SquashAmount(double Age, float Strength)
	{
		if (Age < 0.0 || Age >= SquashSeconds)
		{
			return 0.f;
		}
		const float Alpha = float(Age / SquashSeconds);
		return Strength * FMath::Square(1.f - Alpha) * FMath::Cos(Alpha * UE_TWO_PI);
	}
}

UArenaFeel* UArenaFeel::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	return World ? World->GetSubsystem<UArenaFeel>() : nullptr;
}

bool UArenaFeel::DoesSupportWorldType(const EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE;
}

TStatId UArenaFeel::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UArenaFeel, STATGROUP_Tickables);
}

double UArenaFeel::Now() const
{
	return GetWorld()->GetRealTimeSeconds();
}

void UArenaFeel::Tick(float DeltaTime)
{
	Super::Tick(DeltaTime);

	// DeltaTime is slowed with the game, so particles freeze along with everything else.
	for (FBit& Bit : Bits)
	{
		Bit.Age += DeltaTime;
	}
	for (FStreak& Streak : Streaks)
	{
		Streak.Age += DeltaTime;
	}
	for (FNumber& Number : Numbers)
	{
		Number.Age += DeltaTime;
	}
	for (FRing& Ring : Rings)
	{
		Ring.Age += DeltaTime;
	}
	Rings.RemoveAll([](const FRing& Ring) { return Ring.Age >= RingLife; });
	Bits.RemoveAll([](const FBit& Bit) { return Bit.Age >= Bit.Life; });
	Streaks.RemoveAll([](const FStreak& Streak) { return Streak.Age >= StreakLife; });
	Numbers.RemoveAll([](const FNumber& Number) { return Number.Age >= NumberLife; });

	UpdateTimeDilation();
	UpdateCamera();
}

void UArenaFeel::Freeze(double Seconds)
{
	if (Now() > FrozenUntil + FreezeCooldown)
	{
		FrozenUntil = Now() + Seconds;
	}
}

void UArenaFeel::UpdateTimeDilation()
{
	const float Wanted = Now() < FrozenUntil ? FrozenDilation : Now() < SlowUntil ? SlowDilation : 1.f;
	if (Wanted != AppliedDilation)
	{
		AppliedDilation = Wanted;
		UGameplayStatics::SetGlobalTimeDilation(this, Wanted);
	}
}

void UArenaFeel::UpdateCamera()
{
	AArenaPlayerPawn* Hero = Cast<AArenaPlayerPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (!Hero)
	{
		return;
	}

	FVector Offset = FVector::ZeroVector;
	float ZoomIn = 0.f;

	const double NudgeAge = Now() - NudgedAt;
	if (NudgedAt >= 0.0 && NudgeAge < NudgeSeconds)
	{
		const float Amount = NudgeAge < NudgeOutSeconds
			? float(NudgeAge / NudgeOutSeconds)
			: 1.f - EaseOut(float((NudgeAge - NudgeOutSeconds) / (NudgeSeconds - NudgeOutSeconds)));
		Offset += NudgeDirection * NudgeDistance * Amount;
		ZoomIn += NudgeZoom * Amount;
	}

	float Jitter = 0.f;
	const double ShakeAge = Now() - ShakenAt;
	if (ShakenAt >= 0.0 && ShakeAge < ShakeSeconds)
	{
		Jitter = ShakeSize * (1.f - float(ShakeAge / ShakeSeconds));
	}
	if (HurtAt >= 0.0 && Now() - HurtAt < HurtFreeze)
	{
		Jitter = FMath::Max(Jitter, HurtJitter);
	}
	Offset += FVector(FMath::FRandRange(-Jitter, Jitter), 0.0, FMath::FRandRange(-Jitter, Jitter));

	if (Now() < SlowUntil)
	{
		// In and back out over the slow motion, with no jump at either end.
		ZoomIn += SlowZoom * FMath::Sin(UE_PI * float((Now() - SlowStartedAt) / (SlowUntil - SlowStartedAt)));
	}
	Hero->ApplyCameraFeel(Offset, 1.f - ZoomIn);
}

void UArenaFeel::OnEnemyHit(AArenaEnemy& Enemy, float Damage, EDamageType Type, const FVector& Direction, const UObject* Source, bool bKilled)
{
	// Hits with no source are debug cheats.
	if (!Source || !ArenaFeel::IsOn())
	{
		return;
	}

	const bool bArrow = Source->IsA<AArenaArrow>();
	const FVector Where = Enemy.GetActorLocation();
	const FVector Push = FVector(Direction.X, 0.0, Direction.Z).GetSafeNormal();

	const double GameNow = GetWorld()->GetTimeSeconds();
	HitCombo = GameNow - LastHitAt < ComboSeconds ? HitCombo + 1 : 1;
	LastHitAt = GameNow;
	if (Enabled(CVarRing))
	{
		Rings.Add({ Where, 0.f });
	}

	// One freeze per throw, arrow or burst, on the first enemy it touches.
	if (Source != LastFreezeSource.Get())
	{
		LastFreezeSource = Source;
		if (Enabled(CVarHitStop))
		{
			Freeze(bArrow ? ArrowFreeze : FlailFreeze);
		}
		if (Enabled(CVarCamera) && !Push.IsNearlyZero())
		{
			NudgeDirection = Push;
			NudgedAt = Now();
		}
	}

	if (!bKilled)
	{
		Enemy.ReactToHit(Push, Type == EDamageType::Magic ? BurstKnock : bArrow ? ArrowKnock : FlailKnock, FlailFreeze);
		if (Enabled(CVarNumbers))
		{
			Numbers.Add({ Where + FVector(0.0, 0.0, 40.0), FMath::RoundToInt32(Damage), 0.f });
		}
	}

	if (Push.IsNearlyZero())
	{
		return;
	}
	if (Enabled(CVarKnockback) && !bKilled)
	{
		for (int32 Index = 0; Index < DustPuffs; ++Index)
		{
			FBit Puff;
			Puff.Start = Where + Push * (Index * 8.0 - 10.0) + FVector(FMath::FRandRange(-10.f, 10.f), 0.0, -22.0);
			Puff.Travel = FVector(0.0, 0.0, 14.0) - Push * 12.0;
			Puff.Age = -0.03f * Index;
			Puff.Life = 0.35f;
			Puff.Size = 8.f;
			Puff.EndSize = 16.f;
			Puff.Color = Dust;
			Bits.Add(Puff);
		}
	}
	if (Enabled(CVarSparks))
	{
		const float Aim = float(FMath::Atan2(Push.Z, Push.X));
		const float HalfCone = FMath::DegreesToRadians(ExitConeDegrees * 0.5f);
		for (int32 Index = 0; Index < ExitSparks; ++Index)
		{
			FBit Spark;
			Spark.Start = Where + Push * Enemy.GetRadius();
			Spark.Travel = OnPlane(Aim + FMath::FRandRange(-HalfCone, HalfCone)) * FMath::FRandRange(30.f, 100.f);
			Spark.Size = 8.f;
			Spark.EndSize = 2.f;
			Spark.Color = Index % 2 ? SparkOrange : SparkGold;
			Bits.Add(Spark);
		}
	}
}

void UArenaFeel::OnEnemyKilled(const AArenaEnemy& Enemy, int32 KillsInCombo, bool bLastOfWave)
{
	if (!ArenaFeel::IsOn())
	{
		return;
	}
	if (Enabled(CVarComboShake) && KillsInCombo > 1)
	{
		ShakeSize = FMath::Min(ShakePerKill * KillsInCombo, MaxShake);
		ShakenAt = Now();
	}
	if (Enabled(CVarSlowMo) && bLastOfWave)
	{
		// Starts after the hit's own freeze, if there is one.
		SlowStartedAt = FMath::Max(Now(), FrozenUntil);
		SlowUntil = SlowStartedAt + SlowSeconds;
	}

	const UPaperSprite* Sprite = Enemy.GetCurrentSprite();
	UTexture2D* Texture = Sprite ? Sprite->GetBakedTexture() : nullptr;
	if (!Enabled(CVarShatter) || !Texture)
	{
		return;
	}
	const FVector Push = Enemy.GetLastHitDirection() * 40.0;
	const float Width = Texture->GetSizeX() * ArenaArt::PixelScale;
	const float Height = Texture->GetSizeY() * ArenaArt::PixelScale;
	for (int32 Row = 0; Row < ChunksPerSide; ++Row)
	{
		for (int32 Column = 0; Column < ChunksPerSide; ++Column)
		{
			const FVector2D FromCenter((Column + 0.5) / ChunksPerSide - 0.5, 0.5 - (Row + 0.5) / ChunksPerSide);
			FBit Chunk;
			Chunk.Start = Enemy.GetActorLocation() + FVector(FromCenter.X * Width, 0.0, FromCenter.Y * Height);
			// The middle piece has no outward direction, so it just rides the hit.
			Chunk.Travel = FVector(FromCenter.X, 0.0, FromCenter.Y) * FMath::FRandRange(150.f, 260.f) + Push;
			Chunk.Life = ShatterBlack + 0.45f;
			Chunk.Size = Width / ChunksPerSide;
			Chunk.EndSize = Chunk.Size * 0.4f;
			Chunk.Color = Enemy.GetPieceTint();
			Chunk.Texture = Texture;
			Chunk.Uv = FVector2D(double(Column) / ChunksPerSide, double(Row) / ChunksPerSide);
			Chunk.HoldBlack = ShatterBlack;
			Chunk.Spin = FMath::FRandRange(-360.f, 360.f);
			Bits.Add(Chunk);
		}
	}
}

void UArenaFeel::OnHeroHurt(const AArenaPlayerPawn& Hero, float Damage)
{
	if (Enabled(CVarNumbers))
	{
		Numbers.Add({ Hero.GetActorLocation() + FVector(0.0, 0.0, 50.0), FMath::RoundToInt32(Damage), 0.f, true });
	}
	if (Enabled(CVarHurt))
	{
		HurtAt = Now();
		Freeze(HurtFreeze);
	}
}

void UArenaFeel::OnSpecialWindUp(const FVector& Center, float Seconds)
{
	if (!Enabled(CVarGather))
	{
		return;
	}
	for (int32 Index = 0; Index < GatherSparks; ++Index)
	{
		// Staggered starts, but every spark lands as the burst goes off.
		const float Delay = Seconds * 0.5f * Index / GatherSparks;
		const FVector Out = OnPlane(UE_TWO_PI * Index / GatherSparks) * GatherRadius;
		FBit Spark;
		Spark.Start = Center + Out;
		Spark.Travel = -Out;
		Spark.Age = -Delay;
		Spark.Life = Seconds - Delay;
		Spark.Size = 5.f;
		Spark.EndSize = 9.f;
		Spark.Color = SparkGold;
		Spark.bSpeedsUp = true;
		Bits.Add(Spark);
	}
}

void UArenaFeel::OnArrowMoved(const FVector& From, const FVector& To)
{
	if (Enabled(CVarArrowTrail))
	{
		Streaks.Add({ From, To, 0.f });
	}
}

void UArenaFeel::Draw(AHUD& HUD, float Width, float Height) const
{
	const FVector Origin = HUD.Project(FVector::ZeroVector);
	const float PixelsPerUnit = float(HUD.Project(FVector(100.0, 0.0, 0.0)).X - Origin.X) / 100.f;

	for (const FStreak& Streak : Streaks)
	{
		const float Alpha = Streak.Age / StreakLife;
		FLinearColor Color = FMath::Lerp(SparkGold, SparkOrange, Alpha);
		Color.A = 1.f - Alpha;
		const FVector From = HUD.Project(Streak.From);
		const FVector To = HUD.Project(Streak.To);
		HUD.DrawLine(From.X, From.Y, To.X, To.Y, Color, FMath::Max(1.f, 8.f * (1.f - Alpha) * PixelsPerUnit));
	}

	for (const FRing& Ring : Rings)
	{
		const float Alpha = Ring.Age / RingLife;
		const float Radius = FMath::Lerp(RingStart, RingEnd, EaseOut(Alpha));
		const float Size = 6.f * (1.f - Alpha * 0.5f) * PixelsPerUnit;
		FLinearColor Color = SparkGold;
		Color.A = 1.f - Alpha * Alpha;
		for (int32 Index = 0; Index < RingPixels; ++Index)
		{
			const FVector Screen = HUD.Project(Ring.Center + OnPlane(UE_TWO_PI * Index / RingPixels) * Radius);
			HUD.DrawRect(Color, Screen.X - Size * 0.5f, Screen.Y - Size * 0.5f, Size, Size);
		}
	}

	for (const FBit& Bit : Bits)
	{
		if (Bit.Age < 0.f)
		{
			continue;
		}
		const float Alpha = FMath::Clamp((Bit.Age - Bit.HoldBlack) / (Bit.Life - Bit.HoldBlack), 0.f, 1.f);
		const FVector Screen = HUD.Project(Bit.Start + Bit.Travel * (Bit.bSpeedsUp ? Alpha * Alpha : EaseOut(Alpha)));
		const float Size = FMath::Lerp(Bit.Size, Bit.EndSize, Alpha) * PixelsPerUnit;
		FLinearColor Color = Bit.Color;
		// Pulled sparks stay bright as they arrive; everything else fades as it slows.
		Color.A *= Bit.bSpeedsUp ? 1.f : 1.f - Alpha * Alpha;
		const float X = float(Screen.X) - Size * 0.5f;
		const float Y = float(Screen.Y) - Size * 0.5f;
		if (UTexture2D* Texture = Bit.Texture.Get())
		{
			const FLinearColor Tint = Bit.Age < Bit.HoldBlack ? FLinearColor::Black : Color;
			constexpr float Piece = 1.f / ChunksPerSide;
			HUD.DrawTexture(Texture, X, Y, Size, Size, Bit.Uv.X, Bit.Uv.Y, Piece, Piece, Tint,
				BLEND_Translucent, 1.f, false, Bit.Spin * Alpha, FVector2D(0.5, 0.5));
		}
		else
		{
			HUD.DrawRect(Color, X, Y, Size, Size);
		}
	}

	UFont* Font = GEngine->GetLargeFont();
	for (const FNumber& Number : Numbers)
	{
		const float Alpha = FMath::Max(0.f, Number.Age - NumberHold) / (NumberLife - NumberHold);
		const FVector Screen = HUD.Project(Number.Where + FVector(0.0, 0.0, NumberRise * EaseOut(Alpha)));
		const FString Text = FString::Printf(TEXT("-%d"), Number.Amount);
		const float Scale = 1.f + 0.4f * FMath::Max(0.f, 1.f - Number.Age / 0.1f);
		const float Fade = 1.f - FMath::Square(Alpha);
		float W, H;
		HUD.GetTextSize(Text, W, H, Font, Scale);
		HUD.DrawText(Text, FLinearColor(0.f, 0.f, 0.f, Fade * 0.8f), Screen.X - W * 0.5f + 2.f, Screen.Y - H * 0.5f + 2.f, Font, Scale);
		const FLinearColor& Base = Number.bHero ? HurtRed : SparkGold;
		HUD.DrawText(Text, FLinearColor(Base.R, Base.G, Base.B, Fade), Screen.X - W * 0.5f, Screen.Y - H * 0.5f, Font, Scale);
	}

	if (Enabled(CVarHype))
	{
		DrawHypeMeter(HUD, Width, Height);
	}

	float EdgeOpacity = 0.f;
	const double HurtAge = Now() - HurtAt;
	if (HurtAt >= 0.0 && HurtAge < HurtSeconds)
	{
		EdgeOpacity = 0.6f * (1.f - float(HurtAge / HurtSeconds));
	}
	const AArenaPlayerPawn* Hero = Cast<AArenaPlayerPawn>(UGameplayStatics::GetPlayerPawn(this, 0));
	if (Enabled(CVarLowHealth) && Hero && !Hero->GetHealth().IsDead()
		&& Hero->GetHealth().GetHealth() < Hero->GetHealth().GetMaxHealth() * LowHealth)
	{
		// Each beat jumps to its strongest, then eases off until the next.
		const float Beat = float(FMath::Frac(GetWorld()->GetTimeSeconds() * BeatsPerSecond));
		EdgeOpacity = FMath::Max(EdgeOpacity, FMath::Lerp(PulseHigh, PulseLow, EaseOut(Beat)));
	}
	if (EdgeOpacity > 0.f)
	{
		DrawScreenEdge(HUD, Width, Height, EdgeOpacity);
	}
}

void UArenaFeel::DrawScreenEdge(AHUD& HUD, float Width, float Height, float Opacity)
{
	// Nested frames, strongest at the edge of the screen.
	const float Band = Height * 0.025f;
	for (int32 Index = 0; Index < HurtBands; ++Index)
	{
		FLinearColor Color = HurtRed;
		Color.A = Opacity * (1.f - float(Index) / HurtBands);
		const float In = Band * Index;
		HUD.DrawRect(Color, In, In, Width - In * 2.f, Band);
		HUD.DrawRect(Color, In, Height - In - Band, Width - In * 2.f, Band);
		HUD.DrawRect(Color, In, In + Band, Band, Height - (In + Band) * 2.f);
		HUD.DrawRect(Color, Width - In - Band, In + Band, Band, Height - (In + Band) * 2.f);
	}
}

void UArenaFeel::DrawHypeMeter(AHUD& HUD, float Width, float Height) const
{
	const double SinceHit = GetWorld()->GetTimeSeconds() - LastHitAt;
	if (HitCombo < 2 || SinceHit >= ComboSeconds)
	{
		return;
	}

	constexpr float BlockWidth = 22.f;
	constexpr float BlockHeight = 9.f;
	constexpr float BlockGap = 3.f;
	const float X = Width - 60.f;
	const float Bottom = Height * 0.5f + HypeBlocks * (BlockHeight + BlockGap) * 0.5f;
	const float Fade = float(FMath::Clamp((ComboSeconds - SinceHit) / 0.4, 0.0, 1.0));

	FLinearColor Top = Mint;
	for (int32 Index = 0; Index < HypeBlocks; ++Index)
	{
		const FLinearColor Lit = Index < 4 ? Mint : Index < 8 ? SparkGold : SparkOrange;
		const bool bLit = Index < HitCombo;
		Top = bLit ? Lit : Top;
		FLinearColor Color = bLit ? Lit : FLinearColor(0.05f, 0.04f, 0.06f, 0.7f);
		Color.A *= Fade;
		HUD.DrawRect(Color, X, Bottom - (Index + 1) * (BlockHeight + BlockGap), BlockWidth, BlockHeight);
	}

	UFont* Font = GEngine->GetLargeFont();
	const FString Text = FString::FromInt(HitCombo);
	const float Scale = 2.2f + 0.8f * FMath::Max(0.f, 1.f - float(SinceHit) / 0.12f);
	float W, H;
	HUD.GetTextSize(Text, W, H, Font, Scale);
	Top.A = Fade;
	HUD.DrawText(Text, FLinearColor(0.f, 0.f, 0.f, Fade * 0.8f), X - 14.f - W + 2.f, Height * 0.5f - H * 0.5f + 2.f, Font, Scale);
	HUD.DrawText(Text, Top, X - 14.f - W, Height * 0.5f - H * 0.5f, Font, Scale);
}
