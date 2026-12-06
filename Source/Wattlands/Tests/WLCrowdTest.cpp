#include "WLCrowd.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdTest, "Wattlands.Crowd.Select",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdTest::RunTest(const FString& Parameters)
{
	const FVector Player(0.f, 0.f, 0.f);
	TArray<int32> Chosen;

	// Nothing in reach: no figure is swapped, the baked crowd stays
	TArray<FVector> Far;
	for (int32 i = 0; i < 5; ++i)
	{
		Far.Add(FVector((i + 1) * WLCrowd::ReachCm * 1.5f, 0.f, 0.f));
	}
	TestEqual(TEXT("nothing in reach"), WLCrowd::Select(Far, Player, WLCrowd::ReachCm, WLCrowd::PoolSize, Chosen), 0);
	TestEqual(TEXT("out cleared"), Chosen.Num(), 0);

	// Everything in reach and room for all of it, nearest first
	TArray<FVector> Places { FVector(3000.f, 0.f, 0.f), FVector(100.f, 0.f, 0.f), FVector(-2000.f, 0.f, 0.f) };
	TestEqual(TEXT("all chosen"), WLCrowd::Select(Places, Player, WLCrowd::ReachCm, WLCrowd::PoolSize, Chosen), 3);
	TestEqual(TEXT("nearest first"), Chosen[0], 1);
	TestEqual(TEXT("second"), Chosen[1], 2);
	TestEqual(TEXT("farthest last"), Chosen[2], 0);

	// More figures in reach than places in the pool: the nearest ones win, no more than the pool. Build more
	// places than the pool has slots, or the check would index past the end when the pool grows
	TArray<FVector> Crowd;
	const int32 Extra = 12;
	for (int32 i = 0; i < WLCrowd::PoolSize + Extra; ++i)
	{
		Crowd.Add(FVector(0.f, 10.f * (WLCrowd::PoolSize + Extra - i), 0.f));
	}
	TestEqual(TEXT("pool size"), WLCrowd::Select(Crowd, Player, WLCrowd::ReachCm, WLCrowd::PoolSize, Chosen),
		WLCrowd::PoolSize);
	TestEqual(TEXT("closest of the crowd"), Chosen[0], Crowd.Num() - 1);
	TestEqual(TEXT("last one in the pool"), Chosen[WLCrowd::PoolSize - 1], Crowd.Num() - WLCrowd::PoolSize);

	// 53.2: a place the pool already shows keeps its slot while a slightly closer one appears; only a place
	// more than the margin closer pushes it out. Without the margin the two trade the slot every few frames,
	// which turns one baked pose and one animated figure over and back — the flicker the rider saw
	TArray<FVector> Pair { FVector(1000.f, 0.f, 0.f), FVector(1050.f, 0.f, 0.f) };
	const TArray<int32> ShownFar { 1 }; // the pool holds the second place now
	TestEqual(TEXT("the shown place keeps its slot"), WLCrowd::Select(Pair, Player, WLCrowd::ReachCm, 1, Chosen, ShownFar, WLCrowd::KeepCm), 1);
	TestEqual(TEXT("still the shown place"), Chosen[0], 1);
	TestEqual(TEXT("without the margin the nearer place wins"), WLCrowd::Select(Pair, Player, WLCrowd::ReachCm, 1, Chosen), 1);
	TestEqual(TEXT("nearest without margin"), Chosen[0], 0);
	TArray<FVector> Apart { FVector(1000.f, 0.f, 0.f), FVector(1000.f + WLCrowd::KeepCm + 100.f, 0.f, 0.f) };
	TestEqual(TEXT("a place past the margin pushes the shown one out"), WLCrowd::Select(Apart, Player, WLCrowd::ReachCm, 1, Chosen, ShownFar, WLCrowd::KeepCm), 1);
	TestEqual(TEXT("the clearly closer place takes the slot"), Chosen[0], 0);

	// Only what is in reach counts, the rest of the crowd does not fill the pool
	Crowd.Reset();
	Crowd.Add(FVector(100.f, 0.f, 0.f));
	for (int32 i = 0; i < 40; ++i)
	{
		Crowd.Add(FVector(0.f, WLCrowd::ReachCm + 100.f + 10.f * i, 0.f));
	}
	TestEqual(TEXT("only the one in reach"), WLCrowd::Select(Crowd, Player, WLCrowd::ReachCm, WLCrowd::PoolSize, Chosen), 1);

	// The edge itself still counts, a centimetre past it does not; height is ignored (the road climbs)
	TArray<FVector> Edge { FVector(WLCrowd::ReachCm, 0.f, 0.f), FVector(WLCrowd::ReachCm + 1.f, 0.f, 0.f) };
	TestEqual(TEXT("edge counts"), WLCrowd::Select(Edge, Player, WLCrowd::ReachCm, WLCrowd::PoolSize, Chosen), 1);
	TestEqual(TEXT("edge index"), Chosen[0], 0);
	TestEqual(TEXT("climb ignored"), WLCrowd::Select(Edge, FVector(0.f, 0.f, 800.f), WLCrowd::ReachCm, 1, Chosen), 1);

	// A pool of zero and an empty crowd stay silent instead of writing past the end
	TestEqual(TEXT("no slots"), WLCrowd::Select(Places, Player, WLCrowd::ReachCm, 0, Chosen), 0);
	TestEqual(TEXT("no crowd"), WLCrowd::Select(TArray<FVector>(), Player, WLCrowd::ReachCm, WLCrowd::PoolSize, Chosen), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdWalkTest, "Wattlands.Crowd.Walk",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdWalkTest::RunTest(const FString& Parameters)
{
	const FVector Along(1.f, 0.f, 0.f);
	const float Quarter = WLCrowd::WalkPeriodS * 0.25f;

	// 54.2: the walker keeps to the direction of travel. At the start of its lap it stands at the rear end
	// of the stretch, at a quarter of the lap halfway along it, and at the end it has walked forwards all
	// the way — never backwards
	const WLCrowd::FWalkPose Start = WLCrowd::WalkPose(Along, 0.f, 0.f, 1.f);
	TestTrue(TEXT("starts at the rear end"), FMath::IsNearlyEqual(Start.Offset.X, -WLCrowd::WalkAlongCm, 0.01f));
	TestTrue(TEXT("at the outer edge of its weave"), FMath::IsNearlyEqual(Start.Offset.Y, -WLCrowd::WalkAcrossCm, 0.01f));
	TestTrue(TEXT("and gone for the step back"), FMath::IsNearlyZero(Start.Wrap, 0.001f));

	const WLCrowd::FWalkPose Middle = WLCrowd::WalkPose(Along, 0.f, WLCrowd::WalkPeriodS * 0.5f, 1.f);
	TestTrue(TEXT("halfway along the stretch"), FMath::IsNearlyZero(Middle.Offset.X, 0.01f));
	TestTrue(TEXT("crossed its weave to the far edge"), FMath::IsNearlyEqual(Middle.Offset.Y, WLCrowd::WalkAcrossCm, 0.01f));
	TestTrue(TEXT("fully visible"), FMath::IsNearlyEqual(Middle.Wrap, 1.f, 0.001f));

	// Just before the end of the lap: the whole stretch is walked and the figure is nearly gone
	const WLCrowd::FWalkPose End = WLCrowd::WalkPose(Along, 0.f, WLCrowd::WalkPeriodS * 0.99f, 1.f);
	TestTrue(TEXT("walked the whole stretch forwards"), FMath::IsNearlyEqual(End.Offset.X, WLCrowd::WalkAlongCm, 0.025f * WLCrowd::WalkAlongCm));
	TestTrue(TEXT("faded out at the far end too"), End.Wrap < 0.05f);

	// One way only: over the whole lap the walker never turns back, so the body never faces against the
	// direction of travel and never steps farther back than the start of its stretch
	float Previous = -WLCrowd::WalkAlongCm - 1.f;
	for (int32 i = 0; i < 64; ++i)
	{
		const float Clock = WLCrowd::WalkPeriodS * i / 64.f;
		const WLCrowd::FWalkPose Pose = WLCrowd::WalkPose(Along, 0.f, Clock, 1.f);
		TestTrue(TEXT("moves towards the end of the stretch"), Pose.Offset.X >= Previous - 0.01f
			&& FMath::Abs(Pose.Offset.X) <= WLCrowd::WalkAlongCm + 0.01f
			&& FMath::Abs(Pose.Offset.Y) <= WLCrowd::WalkAcrossCm + 0.01f);
		TestTrue(TEXT("faces along the pavement, never against the traffic"),
			FMath::Abs(FRotator::NormalizeAxis(Pose.Yaw)) < 30.f);
		// The body faces where the feet go: the direction of the path a moment before to a moment after
		const float Eps = WLCrowd::WalkPeriodS * 0.001f;
		const FVector Step = WLCrowd::WalkPose(Along, 0.f, Clock + Eps, 1.f).Offset
			- WLCrowd::WalkPose(Along, 0.f, FMath::Max(Clock - Eps, 0.f), 1.f).Offset;
		TestTrue(FString::Printf(TEXT("faces the way it walks at %.2f s"), Clock),
			FMath::Abs(FRotator::NormalizeAxis(Pose.Yaw - Step.Rotation().Yaw)) < 1.f);
		Previous = Pose.Offset.X;
	}

	// Faded out at the end of reach: the stretch shrinks to the figure's own place, so the baked pose can
	// take over without a jump
	TestTrue(TEXT("fades to the place"), WLCrowd::WalkPose(Along, 1.3f, 2.7f, 0.f).Offset.IsNearlyZero());
	TestTrue(TEXT("half way out"), WLCrowd::WalkPose(Along, 0.f, Quarter, 0.5f).Offset.Equals(
		WLCrowd::WalkPose(Along, 0.f, Quarter, 1.f).Offset * 0.5f, 0.01f));

	// The pavement's direction carries the walk with it: a row walking the other way walks along -X
	const WLCrowd::FWalkPose Back = WLCrowd::WalkPose(FVector(-1.f, 0.f, 0.f), 0.f, WLCrowd::WalkPeriodS * 0.75f, 1.f);
	TestTrue(TEXT("walks the other way"), FMath::IsNearlyEqual(Back.Offset.X, -0.5f * WLCrowd::WalkAlongCm, 0.01f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdLoopsTest, "Wattlands.Crowd.Loops",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdLoopsTest::RunTest(const FString& Parameters)
{
	using WLCrowd::ELoop;
	// 96.2: the standing crowd's loops by weight, drawn as AddSpectators draws them, over consecutive places
	const auto Draw = [](uint32 Place) { return WLCrowd::StandLoopAt(Place); };
	constexpr uint32 N = 10000;
	int32 Counts[static_cast<int32>(ELoop::Count)] = {};
	int32 SameAsNeighbour = 0;
	for (uint32 i = 0; i < N; ++i)
	{
		const ELoop Loop = Draw(i);
		++Counts[static_cast<int32>(Loop)];
		SameAsNeighbour += Loop == Draw(i + 1) ? 1 : 0;
	}
	const TPair<ELoop, float> Weights[] = { { ELoop::Idle, 0.30f }, { ELoop::Clap, 0.20f }, { ELoop::Peer, 0.15f },
		{ ELoop::Wave, 0.10f }, { ELoop::Point, 0.10f }, { ELoop::FistPump, 0.08f }, { ELoop::Bounce, 0.07f } };
	for (const TPair<ELoop, float>& W : Weights)
	{
		const float Share = Counts[static_cast<int32>(W.Key)] / static_cast<float>(N);
		TestTrue(FString::Printf(TEXT("loop %d drawn %.3f, weight %.2f"), static_cast<int32>(W.Key), Share, W.Value),
			FMath::Abs(Share - W.Value) < 0.02f);
	}
	// Talking belongs to pairs, the card to sign holders, the stride to pedestrians
	TestEqual(TEXT("never talk"), Counts[static_cast<int32>(ELoop::Talk)], 0);
	TestEqual(TEXT("never hold"), Counts[static_cast<int32>(ELoop::Hold)], 0);
	TestEqual(TEXT("never walk"), Counts[static_cast<int32>(ELoop::Walk)], 0);
	TestEqual(TEXT("never cheer (that one is the baked cheering pose's)"), Counts[static_cast<int32>(ELoop::Cheer)], 0);
	// A row does not stand as one gesture: the chance two neighbours match is the sum of the squared weights (18 %)
	TestTrue(FString::Printf(TEXT("neighbours share a loop %.3f"), SameAsNeighbour / static_cast<float>(N)),
		SameAsNeighbour < 0.3f * N);
	// The start is where the loop shows the baked pose (make_people_models.py REST, ARMS_UP, LISTEN): standing
	// in the rest window; arms up at a zero crossing of the 2 Hz swing (8 per loop) inside the gesture; the
	// listener in talk's pause; the walk on the baked stride, left leg forward (4 strides per loop, sine > 0.9);
	// the card holder where its sway (one per loop) passes zero
	using WLCrowd::EStart;
	const auto Sine = [](float Cycles) { return FMath::Sin(2.f * UE_PI * Cycles); };
	for (uint32 i = 0; i < 5000; ++i)
	{
		const uint32 Hash = WLCrowd::CrowdHash(i);
		const float Rest = WLCrowd::StartPhase(ELoop::Clap, EStart::Rest, Hash);
		const float Up = WLCrowd::StartPhase(ELoop::Cheer, EStart::ArmsUp, Hash);
		const float Listen = WLCrowd::StartPhase(ELoop::Talk, EStart::Listener, Hash);
		const float Walk = WLCrowd::StartPhase(ELoop::Walk, EStart::Rest, Hash);
		const float Hold = WLCrowd::StartPhase(ELoop::Hold, EStart::Rest, Hash);
		if (Rest < 0.86f || Rest > 0.99f || Up < 0.37f || Up > 0.57f || FMath::Abs(Sine(8.f * Up)) > 1e-3f
			|| Listen < 0.43f || Listen > 0.49f || Sine(4.f * Walk) < 0.9f || FMath::Abs(Sine(Hold)) > 0.1f
			|| Walk < 0.f || Walk >= 1.f || Hold < 0.f || Hold >= 1.f)
		{
			AddError(FString::Printf(TEXT("start phase rest %.4f up %.4f listen %.4f walk %.4f hold %.4f out of its ")
				TEXT("window for hash %u"), Rest, Up, Listen, Walk, Hold, Hash));
			break;
		}
	}
	TestEqual(TEXT("never signup (the raised card's)"), Counts[static_cast<int32>(ELoop::SignUp)], 0);
	// 96.3: the raised card starts at make_people_models.py's SIGNUP_START, the baked pose
	// within a frame of it (make_people_models.py checks the handover there), never all on the same frame
	float UpMin = 1.f, UpMax = 0.f;
	for (uint32 i = 0; i < 1000; ++i)
	{
		const float Up = WLCrowd::StartPhase(ELoop::SignUp, EStart::Rest, WLCrowd::CrowdHash(i));
		UpMin = FMath::Min(UpMin, Up);
		UpMax = FMath::Max(UpMax, Up);
	}
	TestTrue(FString::Printf(TEXT("signup starts at its baked pose: %.4f..%.4f"), UpMin, UpMax),
		UpMin >= 0.49f && UpMax <= 0.51f && UpMax - UpMin > 0.01f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdSignsTest, "Wattlands.Crowd.Signs",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdSignsTest::RunTest(const FString& Parameters)
{
	// 96.3: which group members hold a placard, from the group's hash only
	constexpr uint32 N = 20000;
	for (uint32 i = 0; i < 100; ++i)
	{
		TestEqual(TEXT("none at the lowest liveliness"), WLCrowd::SignMembers(WLCrowd::CrowdHash(i), 4, 0, false), 0u);
	}
	for (const bool bRace : { false, true })
	{
		for (const int32 Life : { 1, 2 })
		{
			const float Target = (bRace ? 0.025f : 0.06f) * Life;
			int32 Groups = 0;
			for (uint32 i = 0; i < N; ++i)
			{
				const uint32 Hash = WLCrowd::CrowdHash(i ^ 0x51A6u);
				const int32 Count = 1 + static_cast<int32>(i % 6);
				const uint32 Bits = WLCrowd::SignMembers(Hash, Count, Life, bRace);
				Groups += Bits != 0u ? 1 : 0;
				const int32 Members = FMath::CountBits(Bits);
				if (Members > 2 || (Bits >> Count) != 0u || (Count < 3 && Members > 1)
					|| Bits != WLCrowd::SignMembers(Hash, Count, Life, bRace))
				{
					AddError(FString::Printf(TEXT("group %u of %d: members 0x%x"), i, Count, Bits));
					return false;
				}
			}
			const float Rate = Groups / static_cast<float>(N);
			TestTrue(FString::Printf(TEXT("race %d life %d: %.4f of the groups, target %.3f"), bRace, Life, Rate, Target),
				FMath::Abs(Rate - Target) < 0.15f * Target);
		}
	}
	int32 Raised = 0;
	for (uint32 i = 0; i < N; ++i)
	{
		Raised += WLCrowd::SignKind(WLCrowd::CrowdHash(i)) == WLCrowd::EPlacard::Raised ? 1 : 0;
	}
	const float Share = Raised / static_cast<float>(N);
	TestTrue(FString::Printf(TEXT("raised share %.3f"), Share), Share > 0.45f && Share < 0.55f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdCardPoseTest, "Wattlands.Crowd.CardPose",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdCardPoseTest::RunTest(const FString& Parameters)
{
	// 96.3: a figure facing +X holds its card; its right hand is on its right, +Y in UE
	const FVector Facing(1.f, 0.f, 0.f), Scale(0.02f, 0.62f, 0.44f);
	const FVector L(30.f, -25.f, 130.f), R(30.f, 25.f, 130.f);
	const FTransform Level = WLCrowd::CardPose(L, R, Facing, Scale);
	TestTrue(TEXT("level hands: no roll"), FMath::IsNearlyZero(Level.Rotator().Roll, 0.01f));
	TestTrue(TEXT("level hands: the print faces the road"), Level.GetUnitAxis(EAxis::X).Equals(Facing, 1e-4f));
	TestTrue(TEXT("level hands: upright"), Level.GetUnitAxis(EAxis::Z).Equals(FVector::UpVector, 1e-4f));
	TestTrue(TEXT("centre 3 cm in front of the hands"), Level.GetLocation().Equals(FVector(33.f, 0.f, 130.f), 0.01f));
	TestTrue(TEXT("scale kept"), Level.GetScale3D().Equals(Scale));
	// The right hand 10 cm higher: the card's right edge (+Y) goes up with it, and the card stays upright
	const FTransform Tilted = WLCrowd::CardPose(L, R + FVector(0.f, 0.f, 10.f), Facing, Scale);
	TestTrue(TEXT("right hand up: the right edge rises"), Tilted.GetUnitAxis(EAxis::Y).Z > 0.15f);
	TestTrue(TEXT("still upright"), Tilted.GetUnitAxis(EAxis::Z).Z > 0.9f);
	TestTrue(TEXT("rolled"), FMath::Abs(Tilted.Rotator().Roll) > 5.f);
	const FTransform Other = WLCrowd::CardPose(L + FVector(0.f, 0.f, 10.f), R, Facing, Scale);
	TestTrue(TEXT("left hand up: the other way"), Other.Rotator().Roll * Tilted.Rotator().Roll < 0.f);
	// Sides swapped (a rig with mirrored names): still upright, never upside down
	TestTrue(TEXT("swapped hands stay upright"), WLCrowd::CardPose(R, L, Facing, Scale).GetUnitAxis(EAxis::Z).Z > 0.99f);
	// Facing another way: X follows it
	const FVector Side(0.f, 1.f, 0.f);
	const FTransform Turned = WLCrowd::CardPose(FVector(-25.f, 0.f, 0.f), FVector(25.f, 0.f, 0.f), Side, Scale);
	TestTrue(TEXT("turns with the figure"), Turned.GetUnitAxis(EAxis::X).Equals(Side, 1e-4f) && Turned.GetUnitAxis(EAxis::Z).Z > 0.99f);
	// The raised card is held by its lower part: lifted along its own up axis, only overhead
	TestTrue(TEXT("lifted along its up axis"), WLCrowd::CardPose(L, R, Facing, Scale, 14.f).GetLocation()
		.Equals(FVector(33.f, 0.f, 144.f), 0.01f));
	TestEqual(TEXT("no lift at the chest"), WLCrowd::CardLift(1.44f), 0.f);
	TestTrue(TEXT("full lift overhead"), FMath::IsNearlyEqual(WLCrowd::CardLift(1.69f), 0.14f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdReactTest, "Wattlands.Crowd.React",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdReactTest::RunTest(const FString& Parameters)
{
	using WLCrowd::ELoop;
	// 96.4: the family of a loop; a switch at the seam must stay in it, or it would cut away from frame 0
	const auto Family = [](ELoop Loop)
	{
		return Loop == ELoop::Walk || Loop == ELoop::Talk ? 2 : Loop == ELoop::Hold || Loop == ELoop::SignUp ? 1 : 0;
	};
	const float Aheads[] = { 6000.f, 2600.f, 2500.f, 1000.f, 0.f, -600.f, -601.f, -1500.f, -2000.f, -2001.f, -9000.f };
	constexpr uint32 N = 1000;
	int32 Switched = 0, Applause = 0, Peering = 0, AtAfterEdge = 0;
	for (uint32 i = 0; i < N; ++i)
	{
		const uint32 Hash = WLCrowd::CrowdHash(i);
		for (int32 Loop = 0; Loop < static_cast<int32>(ELoop::Count); ++Loop)
		{
			const ELoop Base = static_cast<ELoop>(Loop);
			for (const float Ahead : Aheads)
			{
				for (const bool bRace : { false, true })
				{
					const ELoop Got = WLCrowd::ReactLoop(Base, Ahead, bRace, Hash);
					if (Family(Got) != Family(Base))
					{
						AddError(FString::Printf(TEXT("loop %d at %.0f cm left its family: %d"), Loop, Ahead, static_cast<int32>(Got)));
						return false;
					}
				}
			}
			// Talk and walk never react; the card goes up only in the window around the pass
			if (Base == ELoop::Talk || Base == ELoop::Walk)
			{
				TestEqual(TEXT("talk and walk stay"), WLCrowd::ReactLoop(Base, 0.f, true, Hash), Base);
			}
		}
		const ELoop Base = WLCrowd::StandLoopAt(i);
		// Far outside the window (behind, past the applause) the figure plays its own loop
		TestEqual(TEXT("far behind: base"), WLCrowd::ReactLoop(Base, -9000.f, true, Hash), Base);
		Switched += WLCrowd::ReactLoop(ELoop::Idle, 0.f, i & 1u, Hash) != ELoop::Idle ? 1 : 0;
		// After the pass half of them clap, ahead a third look out for the rider; -2000 cm still counts as after
		Applause += WLCrowd::ReactLoop(ELoop::Idle, -1000.f, false, Hash) == ELoop::Clap ? 1 : 0;
		Peering += WLCrowd::ReactLoop(ELoop::Idle, 3000.f, false, Hash) == ELoop::Peer ? 1 : 0;
		AtAfterEdge += WLCrowd::ReactLoop(ELoop::Idle, -2000.f, false, Hash) == ELoop::Clap ? 1 : 0;
		TestEqual(TEXT("past the applause: base"), WLCrowd::ReactLoop(ELoop::Idle, -2001.f, false, Hash), ELoop::Idle);
	}
	TestTrue(FString::Printf(TEXT("after the pass %d of %d clap"), Applause, N), Applause >= 450 && Applause <= 550);
	TestTrue(FString::Printf(TEXT("ahead %d of %d peer"), Peering, N), Peering >= 280 && Peering <= 390);
	TestEqual(TEXT("-2000 cm is still after the pass"), AtAfterEdge, Applause);
	TestTrue(FString::Printf(TEXT("in the window %d of %d switch"), Switched, N), Switched >= 700 && Switched <= 800);
	TestEqual(TEXT("card up in the window"), WLCrowd::ReactLoop(ELoop::Hold, 1000.f, false, 7u), ELoop::SignUp);
	TestEqual(TEXT("card down ahead"), WLCrowd::ReactLoop(ELoop::Hold, 2600.f, false, 7u), ELoop::Hold);
	TestEqual(TEXT("card down behind"), WLCrowd::ReactLoop(ELoop::Hold, -700.f, false, 7u), ELoop::Hold);
	// The window's edges belong to it
	TestEqual(TEXT("card up at -600 cm"), WLCrowd::ReactLoop(ELoop::Hold, -600.f, false, 7u), ELoop::SignUp);
	TestEqual(TEXT("card up at 2500 cm"), WLCrowd::ReactLoop(ELoop::Hold, 2500.f, false, 7u), ELoop::SignUp);
	TestEqual(TEXT("card down at -601 cm"), WLCrowd::ReactLoop(ELoop::Hold, -601.f, false, 7u), ELoop::Hold);
	TestEqual(TEXT("card down at 2501 cm"), WLCrowd::ReactLoop(ELoop::Hold, 2501.f, false, 7u), ELoop::Hold);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdWatchTest, "Wattlands.Crowd.Watch",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdWatchTest::RunTest(const FString& Parameters)
{
	// 96.4: a figure turns towards the rider by at most 35 deg, both ways and across the +-180 seam
	TestTrue(TEXT("clamped left"), FMath::IsNearlyEqual(WLCrowd::WatchYaw(0.f, 90.f, 1.f), 35.f));
	TestTrue(TEXT("clamped right"), FMath::IsNearlyEqual(WLCrowd::WatchYaw(0.f, -120.f, 1.f), -35.f));
	TestTrue(TEXT("small angle kept"), FMath::IsNearlyEqual(WLCrowd::WatchYaw(170.f, -170.f, 1.f), 20.f, 1e-3f));
	TestTrue(TEXT("faded half"), FMath::IsNearlyEqual(WLCrowd::WatchYaw(0.f, 90.f, 0.5f), 17.5f));
	TestEqual(TEXT("fade 0: base heading"), WLCrowd::WatchYaw(30.f, 100.f, 0.f), 0.f);
	// The turn is limited to 120 deg/s and does not overshoot
	const float Dt = 1.f / 60.f;
	TestTrue(TEXT("step limited"), FMath::IsNearlyEqual(WLCrowd::Approach(0.f, 35.f, Dt), 120.f * Dt));
	TestTrue(TEXT("step limited back"), FMath::IsNearlyEqual(WLCrowd::Approach(0.f, -35.f, Dt), -120.f * Dt));
	TestEqual(TEXT("no overshoot"), WLCrowd::Approach(1.f, 1.5f, Dt), 1.5f);
	return true;
}

#endif
