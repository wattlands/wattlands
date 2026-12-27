#pragma once

#include "CoreMinimal.h"

// 122: "Hairpin 12 of 48" on a climb with numbered bends. Pure logic; AWLBike fills the list and shows the text.
namespace WLHairpins
{
	struct FBend
	{
		float AtCm = 0.f;   // along the lap
		int32 Number = 0;   // the sign, counting down to 1 at the top of the climb
		bool bUphill = false;
		// filled by Group
		int32 Count = 0;    // bends of this climb
		int32 Last = 0;     // index of its last bend; the top comes behind it
	};

	inline constexpr float AheadCm = 4000.f;

	// Sorts the bends along the lap and gives each uphill one the size of its climb: a run of uphill bends whose numbers
	// count down one by one. The bend on a valley floor may carry the last number of the descent before it: a climb of one, not shown
	inline void Group(TArray<FBend>& Bends)
	{
		Bends.StableSort([](const FBend& A, const FBend& B) { return A.AtCm < B.AtCm; });
		for (int32 First = 0; First < Bends.Num();)
		{
			int32 Last = First;
			while (Bends[First].bUphill && Last + 1 < Bends.Num() && Bends[Last + 1].bUphill && Bends[Last + 1].Number == Bends[Last].Number - 1)
			{
				++Last;
			}
			for (int32 i = First; i <= Last; ++i)
			{
				Bends[i].Count = Bends[First].bUphill ? Last - First + 1 : 0;
				Bends[i].Last = Last;
			}
			First = Last + 1;
		}
	}

	// The bend whose announcement (AheadCm before it) lies on the stretch just ridden, or INDEX_NONE. A jump (new start, teleport)
	// announces nothing
	inline int32 Passed(TConstArrayView<FBend> Bends, float FromCm, float ToCm)
	{
		if (ToCm <= FromCm || ToCm - FromCm > 5000.f)
		{
			return INDEX_NONE;
		}
		for (int32 i = 0; i < Bends.Num(); ++i)
		{
			const float At = Bends[i].AtCm - AheadCm;
			if (Bends[i].Count > 1 && At > FromCm && At <= ToCm)
			{
				return i;
			}
		}
		return INDEX_NONE;
	}
}
