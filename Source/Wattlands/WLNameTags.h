#pragma once

#include "CoreMinimal.h"

// 107.1: which name tags show. In a bunch the names of a whole field lay on top of each other, so a tag gives way
// to a nearer one that covers the same place on the screen, and none shows right in front of the lens.
namespace WLNameTags
{
	inline constexpr float MinM = 4.f; // nearer than this a name would only cover the rider

	struct FTag
	{
		FVector2D Center = FVector2D::ZeroVector; // on the image plane at distance 1: right, up
		FVector2D Half = FVector2D::ZeroVector;
		float DepthCm = 0.f;
		uint32 Owner = 0; // whose tag; a rider never hides himself with his tag of the frame before
	};

	// Local: the tag in camera space (X ahead, Y right, Z up). A letter is about 0.55 of the text height wide
	inline FTag Make(const FVector& Local, float SizeCm, int32 Letters, uint32 Owner = 0)
	{
		const double Depth = FMath::Max(Local.X, 1.0);
		return { FVector2D(Local.Y, Local.Z) / Depth, FVector2D(0.275 * SizeCm * Letters, 0.5 * SizeCm) / Depth, float(Local.X), Owner };
	}

	inline bool Covers(const FTag& Near, const FTag& Far)
	{
		return Near.DepthCm < Far.DepthCm
			&& FMath::Abs(Near.Center.X - Far.Center.X) < Near.Half.X + Far.Half.X
			&& FMath::Abs(Near.Center.Y - Far.Center.Y) < Near.Half.Y + Far.Half.Y;
	}

	inline bool Shows(const FTag& Tag, const TArray<FTag>& Others)
	{
		return Tag.DepthCm >= MinM * 100.f && !Others.ContainsByPredicate([&Tag](const FTag& Other)
		{
			return Other.Owner != Tag.Owner && Other.DepthCm >= MinM * 100.f && Covers(Other, Tag);
		});
	}

	// Every rider asks once per frame; the answer comes from the tags of the frame before, so the tick order of
	// the riders does not matter.
	// ponytail: a tag that is itself hidden still hides the ones behind it; sort by depth if names go missing
	inline bool Claim(const FTag& Tag, uint64 Frame)
	{
		static TArray<FTag> Last, Now;
		static uint64 NowFrame = 0;
		if (Frame != NowFrame)
		{
			Last = MoveTemp(Now);
			Now.Reset();
			NowFrame = Frame;
		}
		Now.Add(Tag);
		return Shows(Tag, Last);
	}
}
