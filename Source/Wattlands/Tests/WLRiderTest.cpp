#include "WLPose.h"
#include "WLGear.h"
#include "WLBikeContacts.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLRiderLookTest, "Wattlands.Rider.Look",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLRiderLookTest::RunTest(const FString& Parameters)
{
	// 38.7: the road helmet hangs on acc_helmet_road, the time trial helmet with its visor on acc_helmet_tt
	// and the glasses on acc_glasses. What a bike does not wear is written at scale 0 in the pose, and the
	// pose is written again every frame after a mesh swap, so neither a level change nor another figure can
	// bring the wrong helmet back. The three levels stand in for the swap: same bones, same accessories.
	const TCHAR* Paths[] = {
		TEXT("/Game/Rider/rider_male_low/SkeletalMeshes/rider_male_low.rider_male_low"),
		TEXT("/Game/Rider/rider_male_mid/SkeletalMeshes/rider_male_mid.rider_male_mid"),
		TEXT("/Game/Rider/rider_male_high/SkeletalMeshes/rider_male_high.rider_male_high") };
	const TCHAR* Levels[] = { TEXT("low"), TEXT("mid"), TEXT("high") };
	WLPose::FRig Rigs[3];
	for (int32 Level = 0; Level < 3; ++Level)
	{
		const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, Paths[Level]);
		if (!TestNotNull(FString::Printf(TEXT("the %s level is imported (Scripts/build_all.sh)"), Levels[Level]), Mesh))
		{
			return true;
		}
		Rigs[Level] = WLPose::MakeRig(Mesh->GetRefSkeleton());
		if (!TestTrue(FString::Printf(TEXT("the %s level makes a rig"), Levels[Level]), Rigs[Level].bValid))
		{
			return true;
		}
		for (int32 a = 0; a < WLPose::AccessoryCount; ++a)
		{
			if (TestTrue(FString::Printf(TEXT("the %s level has accessory bone %d"), Levels[Level], a), Rigs[Level].Accessory[a] != INDEX_NONE))
			{
				continue;
			}
			return true; // the index below would be -1
		}
	}
	TArray<FTransform> Local, Bike;
	for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
	{
		const uint8 Hidden = WLPose::HiddenAccessoriesForModel(B.Model);
		const bool bTimeTrial = FString(B.Model) == TEXT("bike_tt");
		TestEqual(*FString::Printf(TEXT("%s: the time trial helmet only on the time trial bike"), B.Model),
			(Hidden & uint8(1 << WLPose::HelmetTT)) != 0, !bTimeTrial);
		TestEqual(*FString::Printf(TEXT("%s: the road helmet only off the time trial bike"), B.Model),
			(Hidden & uint8(1 << WLPose::HelmetRoad)) != 0, bTimeTrial);
		TestEqual(*FString::Printf(TEXT("%s: the visor takes the place of the glasses"), B.Model),
			(Hidden & uint8(1 << WLPose::Glasses)) != 0, bTimeTrial);
		for (int32 Level = 0; Level < 3; ++Level)
		{
			WLPose::FInput In = WLPose::Seated(Rigs[Level], B, -UE_HALF_PI);
			In.HiddenAccessories = Hidden;
			if (!TestTrue(*FString::Printf(TEXT("%s, %s level solves"), B.Model, Levels[Level]), WLPose::Solve(Rigs[Level], In, Local, Bike)))
			{
				continue;
			}
			for (int32 a = 0; a < WLPose::AccessoryCount; ++a)
			{
				const bool bShows = (Hidden & (1 << a)) == 0;
				const float Scale = Local[Rigs[Level].Accessory[a]].GetScale3D().GetAbsMax();
				TestTrue(*FString::Printf(TEXT("%s, %s level: accessory %d %s (scale %.3f)"), B.Model, Levels[Level], a,
					bShows ? TEXT("shows") : TEXT("is hidden"), Scale), bShows ? FMath::IsNearlyEqual(Scale, 1.f, 0.001f) : Scale < 0.001f);
			}
		}
	}
	// Bots draw frames from the catalog; the helmet follows the frame they ride, not the player's gear
	int32 TimeTrial = 0, Road = 0;
	for (int32 Bot = 0; Bot < 64; ++Bot)
	{
		const FString Name = FString::Printf(TEXT("Bot %d"), Bot);
		const FString Frame = WLGear::BotItem(Name, EWLGearSlot::Frame);
		const FString Model = WLGear::BikeModel(Frame);
		const uint8 Hidden = WLPose::HiddenAccessoriesForModel(*Model);
		const bool bShowsTT = (Hidden & (1 << WLPose::HelmetTT)) == 0;
		TestEqual(*FString::Printf(TEXT("bot %s (%s) wears the helmet of its frame"), *Name, *Frame), bShowsTT,
			Model == TEXT("bike_tt"));
		(bShowsTT ? TimeTrial : Road)++;
	}
	TestTrue(TEXT("the bot seeds put riders on both helmets"), TimeTrial > 0 && Road > 0);

	// 38.12: the female figure rides the same rig. Her mesh carries the ponytail, which the pose collapses for
	// a short cut and aims where the ride's spring puts its tip; the same bones are in both figures, so a mesh
	// swap shifts no index
	TArray<FTransform> LeanLocal, LeanBike;
	const TCHAR* FemalePaths[] = {
		TEXT("/Game/Rider/rider_female_low/SkeletalMeshes/rider_female_low.rider_female_low"),
		TEXT("/Game/Rider/rider_female_mid/SkeletalMeshes/rider_female_mid.rider_female_mid"),
		TEXT("/Game/Rider/rider_female_high/SkeletalMeshes/rider_female_high.rider_female_high") };
	for (int32 Level = 0; Level < 3; ++Level)
	{
		const USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, FemalePaths[Level]);
		if (!TestNotNull(FString::Printf(TEXT("the female %s level is imported (Scripts/build_all.sh)"), Levels[Level]), Mesh))
		{
			return true;
		}
		const WLPose::FRig Rig = WLPose::MakeRig(Mesh->GetRefSkeleton());
		if (!TestTrue(FString::Printf(TEXT("the female %s level makes a rig"), Levels[Level]), Rig.bValid)
			|| !TestTrue(FString::Printf(TEXT("the female %s level has the tail bones"), Levels[Level]),
				Rig.Ponytail[0] != INDEX_NONE && Rig.Ponytail[1] != INDEX_NONE))
		{
			return true;
		}
		WLPose::FInput In = WLPose::Seated(Rig, WLBikeContacts::Bikes[0], -UE_HALF_PI);
		In.HiddenAccessories = WLPose::HiddenAccessoriesForModel(WLBikeContacts::Bikes[0].Model);
		TestTrue(*FString::Printf(TEXT("the female %s level solves without the tail"), Levels[Level]), WLPose::Solve(Rig, In, Local, Bike));
		for (int32 p = 0; p < 2; ++p)
		{
			TestTrue(*FString::Printf(TEXT("female %s, no ponytail: bone %d is hidden"), Levels[Level], p),
				Local[Rig.Ponytail[p]].GetScale3D().GetAbsMax() < 0.001f);
		}
		In.bPonytail = true;
		In.PonytailTip = In.Hip + FVector(-30.f, 6.f, 40.f); // behind and above, well off the rest line
		TestTrue(*FString::Printf(TEXT("the female %s level solves with the tail"), Levels[Level]), WLPose::Solve(Rig, In, Local, Bike));
		for (int32 p = 0; p < 2; ++p)
		{
			TestTrue(*FString::Printf(TEXT("female %s, ponytail: bone %d shows"), Levels[Level], p),
				FMath::IsNearlyEqual(Local[Rig.Ponytail[p]].GetScale3D().GetAbsMax(), 1.f, 0.001f));
		}
		const FVector Root = Bike[Rig.Ponytail[0]].GetLocation();
		const FVector Ahead = Bike[Rig.Ponytail[0]].TransformPosition(Local[Rig.Ponytail[1]].GetTranslation());
		const float Along = FVector::DotProduct((Ahead - Root).GetSafeNormal(), (In.PonytailTip - Root).GetSafeNormal());
		TestTrue(*FString::Printf(TEXT("female %s: the tail points at its tip, %.3f"), Levels[Level], Along), Along > 0.99f);
		// 38.12: the strip is carried by the spine, so a torso leaning into the bars carries it along and it
		// keeps the small distance to the back it is built with. A tail turned rigidly about the nape changes
		// that distance by several cm, which is how the jersey swallowed it
		In.PonytailTip = FVector::ZeroVector;
		WLPose::FInput Lean = In;
		Lean.TorsoPitch = FMath::DegreesToRadians(40.f);
		if (TestTrue(*FString::Printf(TEXT("female %s: the leaning torso solves"), Levels[Level]),
			WLPose::Solve(Rig, In, Local, Bike) && WLPose::Solve(Rig, Lean, LeanLocal, LeanBike)))
		{
			// Each bone is carried by the spine bone its third lies over, so it keeps exactly the gap the rig
			// was built with — seated and leaning, and against the rig's own reference rather than only
			// against the other pose
			const int32 Carry[2] = { WLPose::Spine4, WLPose::Spine3 };
			for (int32 p = 0; p < 2; ++p)
			{
				const int32 Bone = Rig.Bones[Carry[p]];
				const float Rest = Rig.PonytailCarry[p].GetLocation().Size();
				const float Gap = (Bike[Rig.Ponytail[p]].GetLocation() - Bike[Bone].GetLocation()).Size();
				const float LeanGap = (LeanBike[Rig.Ponytail[p]].GetLocation() - LeanBike[Bone].GetLocation()).Size();
				TestTrue(*FString::Printf(TEXT("female %s: tail bone %d keeps its %.2f cm to the back seated (%.2f) and leaning (%.2f)"),
					Levels[Level], p, Rest, Gap, LeanGap),
					FMath::Abs(Gap - Rest) < 0.01f && FMath::Abs(LeanGap - Rest) < 0.01f);
			}
		}
		// 38.12: the ride builds the tip from the carried line, so it does not read back the turn the last
		// solve made. A tip built on the solved tail feeds its own rotation into the next frame: the tail
		// would creep further back with every frame, whatever the speed
		In.PonytailTip = FVector::ZeroVector;
		const FVector Wind(-5.f, 0.f, 0.f); // what 50 km/h lays on
		if (TestTrue(*FString::Printf(TEXT("female %s: the carried pose solves"), Levels[Level]), WLPose::Solve(Rig, In, Local, Bike)))
		{
			const FVector TipA = WLPose::CarriedTailTip(Rig, Bike, Wind);
			In.PonytailTip = TipA;
			if (TestTrue(*FString::Printf(TEXT("female %s: the wind tip solves"), Levels[Level]), WLPose::Solve(Rig, In, Local, Bike)))
			{
				const FVector TipB = WLPose::CarriedTailTip(Rig, Bike, Wind);
				TestTrue(*FString::Printf(TEXT("female %s: the tip does not read back the tail's own turn"), Levels[Level]),
					TipA.Equals(TipB, 0.01f));
				// And it stays where it is over the frames that follow instead of creeping further back
				const FVector Dir = (Bike[Rig.Ponytail[1]].GetLocation() - Bike[Rig.Ponytail[0]].GetLocation()).GetSafeNormal();
				for (int32 Frame = 0; Frame < 30; ++Frame)
				{
					In.PonytailTip = WLPose::CarriedTailTip(Rig, Bike, Wind);
					if (!WLPose::Solve(Rig, In, Local, Bike))
					{
						break;
					}
					const FVector Next = (Bike[Rig.Ponytail[1]].GetLocation() - Bike[Rig.Ponytail[0]].GetLocation()).GetSafeNormal();
					TestTrue(*FString::Printf(TEXT("female %s: frame %d keeps the tail where the wind put it"), Levels[Level], Frame),
						Next.Equals(Dir, 0.001f));
				}
			}
		}
	}

	// 38.12: the road helmet shows the tail, the time trial helmet tucks it in; the short cut never shows it.
	// Asked of the rule itself, because the pose test above only rides the road bike
	{
		const uint8 RoadHidden = WLPose::HiddenAccessoriesForModel(WLBikeContacts::Bikes[0].Model);
		const uint8 TTHidden = WLPose::HiddenAccessoriesForModel(TEXT("bike_tt"));
		TestTrue(TEXT("the road helmet shows the ponytail"), WLPose::ShowsPonytail(1, RoadHidden));
		TestFalse(TEXT("the time trial helmet tucks the ponytail in"), WLPose::ShowsPonytail(1, TTHidden));
		TestFalse(TEXT("the short cut shows no ponytail"), WLPose::ShowsPonytail(0, RoadHidden));
	}

	// 105.1: from 22 to 31 December the Santa hat takes both helmets; the glasses stay (the time trial visor
	// leaves with its helmet), and the hat does not tuck the ponytail in. The garage asks for the hat off via
	// the ride code, so the helmet being equipped stays visible
	{
		TestFalse(TEXT("21 December is before the hat"), WLPose::SantaHatDay(12, 21));
		TestTrue(TEXT("22 December wears the hat"), WLPose::SantaHatDay(12, 22));
		TestTrue(TEXT("31 December still wears the hat"), WLPose::SantaHatDay(12, 31));
		TestFalse(TEXT("1 January is after the hat"), WLPose::SantaHatDay(1, 1));
		for (const WLBikeContacts::FBike& B : WLBikeContacts::Bikes)
		{
			const uint8 Winter = WLPose::HiddenAccessoriesForModel(B.Model, true);
			TestTrue(*FString::Printf(TEXT("%s: the hat takes the road helmet"), B.Model),
				(Winter & (1 << WLPose::HelmetRoad)) != 0);
			TestTrue(*FString::Printf(TEXT("%s: the hat takes the time trial helmet"), B.Model),
				(Winter & (1 << WLPose::HelmetTT)) != 0);
			TestFalse(*FString::Printf(TEXT("%s: the hat shows"), B.Model), (Winter & (1 << WLPose::Hat)) != 0);
			TestFalse(*FString::Printf(TEXT("%s: the glasses stay under the hat"), B.Model),
				(Winter & (1 << WLPose::Glasses)) != 0);
			TestTrue(*FString::Printf(TEXT("%s: the hat keeps the ponytail"), B.Model),
				WLPose::ShowsPonytail(1, Winter, true));
			const uint8 Summer = WLPose::HiddenAccessoriesForModel(B.Model, false);
			TestTrue(*FString::Printf(TEXT("%s: no hat outside December"), B.Model),
				(Summer & (1 << WLPose::Hat)) != 0);
			TestEqual(*FString::Printf(TEXT("%s: the ponytail follows the helmet again"), B.Model),
				WLPose::ShowsPonytail(1, Summer, false), FString(B.Model) != TEXT("bike_tt"));
		}
	}

	// 105.1: the hat's two tip bones exist in every level and the wind angles bend them; the whole hat is one
	// accessory, so the existing scale test above covers hiding it
	for (int32 Level = 0; Level < 3; ++Level)
	{
		WLPose::FRig& Rig = Rigs[Level];
		if (!TestTrue(*FString::Printf(TEXT("the %s level has the hat tip bones"), Levels[Level]),
			Rig.Hat[0] != INDEX_NONE && Rig.Hat[1] != INDEX_NONE))
		{
			continue;
		}
		WLPose::FInput In = WLPose::Seated(Rig, WLBikeContacts::Bikes[0], -UE_HALF_PI);
		In.HiddenAccessories = WLPose::HiddenAccessoriesForModel(WLBikeContacts::Bikes[0].Model, true);
		In.HatBack = FMath::DegreesToRadians(6.f);
		if (!TestTrue(*FString::Printf(TEXT("the %s level solves with the hat"), Levels[Level]),
			WLPose::Solve(Rig, In, Local, Bike)))
		{
			continue;
		}
		TestTrue(*FString::Printf(TEXT("the %s level: the hat shows in December"), Levels[Level]),
			FMath::IsNearlyEqual(Local[Rig.Accessory[WLPose::Hat]].GetScale3D().GetAbsMax(), 1.f, 0.001f));
		const FTransform Calm = Bike[Rig.Hat[1]];
		const FQuat Calm0 = Bike[Rig.Hat[0]].GetRotation();
		In.HatFlap = FMath::DegreesToRadians(6.f);
		if (TestTrue(*FString::Printf(TEXT("the %s level solves the flapping hat"), Levels[Level]),
			WLPose::Solve(Rig, In, Local, Bike)))
		{
			const float Moved = FVector::Dist(Bike[Rig.Hat[1]].GetLocation(), Calm.GetLocation());
			const float Turn = FMath::RadiansToDegrees(Bike[Rig.Hat[0]].GetRotation().AngularDistance(Calm0));
			TestTrue(*FString::Printf(TEXT("the %s level: the flap turns the hat tip (%.2f cm, %.2f deg)"),
				Levels[Level], Moved, Turn), Moved > 0.01f && Turn > 0.5f);
		}
	}

	// 100.2: the skin tones are measured albedo, light to dark, at skin's red-orange hue: 17.5-25.7 deg in linear
	// HSV. The Monk swatches they replaced lay at 27-38 deg there (32-40 deg in sRGB) and read yellow in the garage
	{
		const TArray<FLinearColor>& Tones = WLGear::SkinTones();
		TestEqual(TEXT("ten skin tones"), Tones.Num(), 10);
		float Previous = 1.f;
		for (int32 i = 0; i < Tones.Num(); ++i)
		{
			const FLinearColor& C = Tones[i];
			const float Luminance = C.GetLuminance();
			const float Hue = C.LinearRGBToHSV().R;
			TestTrue(*FString::Printf(TEXT("tone %d is darker than the one before"), i + 1), Luminance < Previous);
			TestTrue(*FString::Printf(TEXT("tone %d hue %.1f deg lies in 15-26 deg"), i + 1, Hue), Hue > 15.f && Hue < 26.f);
			Previous = Luminance;
		}
	}

	// 38.11: a field of bots is not a row of copies. Skin, gear colours, build and posture come from the
	// seed, the same seed always giving the same rider, and a build between 0.94 and 1.05.
	TSet<FString> Looks;
	TSet<int32> Builds, Postures;
	TSet<FString> Kits;
	TSet<int32> Figures, Styles;
	TSet<FString> Hairs;
	for (int32 Bot = 0; Bot < 64; ++Bot)
	{
		const FString Name = FString::Printf(TEXT("Rennfahrer %d"), Bot + 1);
		const WLGear::FWLBotLook A = WLGear::BotLook(Name);
		const WLGear::FWLBotLook B = WLGear::BotLook(Name);
		TestTrue(*FString::Printf(TEXT("%s: the same seed gives the same look"), *Name),
			A.Skin.Equals(B.Skin) && A.Helmet.Equals(B.Helmet) && A.Glasses.Equals(B.Glasses)
			&& A.Shoes.Equals(B.Shoes) && A.Scale == B.Scale && A.TorsoDeg == B.TorsoDeg
			&& A.Shorts.Equals(B.Shorts) && A.Socks.Equals(B.Socks) && A.Iris.Equals(B.Iris) && A.Print.Equals(B.Print)
			&& A.PrintAmount == B.PrintAmount && A.Sleeves == B.Sleeves
			&& A.Figure == B.Figure && A.Hairstyle == B.Hairstyle && A.Hair.Equals(B.Hair));
		// 38.12: the skin tone is one of the ten skin tones (WLGear::SkinTones), the hair one of the four colours
		TestTrue(*FString::Printf(TEXT("%s: the skin tone comes from the table"), *Name), WLGear::SkinTones().Contains(A.Skin));
		TestTrue(*FString::Printf(TEXT("%s: the hair colour comes from the table"), *Name), WLGear::HairColors().Contains(A.Hair));
		Figures.Add(A.Figure);
		Styles.Add(A.Hairstyle);
		Hairs.Add(A.Hair.ToString());
		TestTrue(*FString::Printf(TEXT("%s: build %.3f within 0.94-1.05"), *Name, A.Scale),
			A.Scale >= 0.94f && A.Scale <= 1.05f);
		TestTrue(*FString::Printf(TEXT("%s: posture %.2f within -4-4 degrees"), *Name, A.TorsoDeg),
			FMath::Abs(A.TorsoDeg) <= 4.f);
		// Colours, build and posture count apart: a build in the key would make every key distinct on its
		// own and the colour check could never fail
		Looks.Add(FString::Printf(TEXT("%s|%s|%s|%s"), *A.Skin.ToString(), *A.Helmet.ToString(),
			*A.Glasses.ToString(), *A.Shoes.ToString()));
		if (A.Sleeves > 0.f)
		{
			AddInfo(FString::Printf(TEXT("-wllook=\"%s\" has contrast sleeves"), *Name));
		}
		Kits.Add(FString::Printf(TEXT("%s|%s|%s|%.0f|%.0f"), *A.Shorts.ToString(), *A.Socks.ToString(), *A.Print.ToString(), A.PrintAmount, A.Sleeves));
		Builds.Add(FMath::RoundToInt(A.Scale * 1000.f));
		Postures.Add(FMath::RoundToInt(A.TorsoDeg * 100.f));
	}
	TestTrue(FString::Printf(TEXT("64 bots wear %d different colour looks"), Looks.Num()), Looks.Num() >= 12);
	TestTrue(FString::Printf(TEXT("64 bots wear %d different kits"), Kits.Num()), Kits.Num() >= 32);
	TestTrue(FString::Printf(TEXT("64 bots have %d different builds"), Builds.Num()), Builds.Num() >= 24);
	TestTrue(FString::Printf(TEXT("64 bots have %d different postures"), Postures.Num()), Postures.Num() >= 24);
	// 38.12: a field is mixed — both figures, both hair styles and at least three hair colours
	TestTrue(FString::Printf(TEXT("64 bots ride %d figures"), Figures.Num()), Figures.Num() == 2);
	TestTrue(FString::Printf(TEXT("64 bots wear %d hair styles"), Styles.Num()), Styles.Num() == 2);
	TestTrue(FString::Printf(TEXT("64 bots wear %d hair colours"), Hairs.Num()), Hairs.Num() >= 3);

	return true;
}

#endif
