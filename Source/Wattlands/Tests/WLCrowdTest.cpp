#include "WLCrowd.h"
#include "WLCrowdAnim.h"
#include "Animation/AnimSequence.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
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
	const TPair<ELoop, float> Weights[] = { { ELoop::Idle, 0.26f }, { ELoop::Clap, 0.16f }, { ELoop::Peer, 0.12f },
		{ ELoop::Wave, 0.09f }, { ELoop::Photo, 0.09f }, { ELoop::Point, 0.08f }, { ELoop::FistPump, 0.06f },
		{ ELoop::Bounce, 0.05f }, { ELoop::Laugh, 0.05f }, { ELoop::Dance, 0.04f } };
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
	TestEqual(TEXT("never cheer2 (a reaction only)"), Counts[static_cast<int32>(ELoop::Cheer2)], 0);
	// A row does not stand as one gesture: the chance two neighbours match is the sum of the squared weights (14 %)
	TestTrue(FString::Printf(TEXT("neighbours share a loop %.3f"), SameAsNeighbour / static_cast<float>(N)),
		SameAsNeighbour < 0.3f * N);
	// The start is where the loop shows the baked pose (make_people_models.py REST, ARMS_UP, LISTEN): standing
	// in the rest window; arms up at the middle of the loop, the frame the baked pose is taken from; the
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
		if (Rest < 0.86f || Rest > 0.99f || FMath::Abs(Up - 0.5f) > 0.00501f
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
	// 110.1: the limits go with the figure's height: a 1.35 m child's raised hands (1.44 m) lift the card fully
	TestTrue(TEXT("full lift over a child"), FMath::IsNearlyEqual(WLCrowd::CardLift(1.44f, 1.35f), 0.14f));
	TestEqual(TEXT("no lift at a tall chest"), WLCrowd::CardLift(1.452f, 1.83f), 0.f);
	// 110.2: the phone shows only between two raised hands that hold it, on an adult as on a child
	TestTrue(TEXT("phone up"), WLCrowd::PhoneShown(15.5f, 1.55f, 1.8f));
	TestTrue(TEXT("phone up, child"), WLCrowd::PhoneShown(16.3f, 1.23f, 1.42f));
	TestFalse(TEXT("hands apart"), WLCrowd::PhoneShown(21.f, 1.5f));
	TestFalse(TEXT("hands together but low"), WLCrowd::PhoneShown(15.f, 1.f));
	TestFalse(TEXT("hands lowered"), WLCrowd::PhoneShown(60.f, 0.8f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdReactTest, "Wattlands.Crowd.React",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdReactTest::RunTest(const FString& Parameters)
{
	using WLCrowd::ELoop;
	// 96.4: the family of a loop; a switch must stay in it, or a card or a stride would turn into a gesture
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
	// 110.2: every loop still has its place: drawn while waiting, as a reaction, or by a card, a pair, a walker
	bool bSeen[static_cast<int32>(ELoop::Count)] = {};
	float JitterMin = 1e6f, JitterMax = -1e6f;
	for (uint32 i = 0; i < N; ++i)
	{
		const uint32 Hash = WLCrowd::CrowdHash(i);
		bSeen[static_cast<int32>(WLCrowd::StandLoopAt(i))] = true;
		bSeen[static_cast<int32>(WLCrowd::ReactLoop(ELoop::Idle, 0.f, i & 1u, Hash))] = true;
		JitterMin = FMath::Min(JitterMin, WLCrowd::ReactJitterCm(Hash));
		JitterMax = FMath::Max(JitterMax, WLCrowd::ReactJitterCm(Hash));
	}
	for (const ELoop Other : { ELoop::Talk, ELoop::Walk, ELoop::Hold, ELoop::SignUp })
	{
		bSeen[static_cast<int32>(Other)] = true;
	}
	for (int32 Loop = 0; Loop < static_cast<int32>(ELoop::Count); ++Loop)
	{
		TestTrue(FString::Printf(TEXT("loop %d is played"), Loop), bSeen[Loop]);
	}
	TestTrue(FString::Printf(TEXT("a group reacts spread over 8 m: %.0f..%.0f"), JitterMin, JitterMax),
		JitterMin >= -400.f && JitterMin < -380.f && JitterMax <= 400.f && JitterMax > 380.f);
	// 110.2: raised arms stay up through a switch; calm poses, the rest windows and the cards enter at the start
	TestEqual(TEXT("cheer to fist pump: inside the gesture"), WLCrowd::EnterPhase(ELoop::Cheer, ELoop::FistPump, 0.5f), 0.16f);
	TestEqual(TEXT("cheer at rest: from the start"), WLCrowd::EnterPhase(ELoop::Cheer, ELoop::FistPump, 0.9f), 0.f);
	TestEqual(TEXT("cheer just starting: from the start"), WLCrowd::EnterPhase(ELoop::Cheer, ELoop::FistPump, 0.05f), 0.f);
	TestEqual(TEXT("idle: from the start"), WLCrowd::EnterPhase(ELoop::Idle, ELoop::Cheer, 0.5f), 0.f);
	TestEqual(TEXT("card up: from the start"), WLCrowd::EnterPhase(ELoop::Hold, ELoop::SignUp, 0.5f), 0.f);
	TestEqual(TEXT("card down: from the start"), WLCrowd::EnterPhase(ELoop::SignUp, ELoop::Hold, 0.5f), 0.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdFiguresTest, "Wattlands.Crowd.Figures",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

// 110.1: children are 2 of 50 draws and never hold a card
bool FWLCrowdFiguresTest::RunTest(const FString& Parameters)
{
	const int32 Range = WLCrowd::PickRange(12, 14);
	TestEqual(TEXT("draws"), Range, 50);
	TArray<int32> Seen;
	Seen.Init(0, 14);
	for (int32 Draw = 0; Draw < Range; ++Draw)
	{
		++Seen[WLCrowd::PickFigure(Draw, 12, false, 0u)];
		const int32 Holder = WLCrowd::PickFigure(Draw, 12, true, WLCrowd::CrowdHash(static_cast<uint32>(Draw)));
		TestTrue(TEXT("a card holder is an adult"), Holder >= 0 && Holder < 12);
	}
	for (int32 i = 0; i < 14; ++i)
	{
		TestEqual(FString::Printf(TEXT("share of figure %d"), i), Seen[i], i < 12 ? 4 : 1);
	}
	// 110.2: a double among the recent figures gives way to an adult that is not there; a new one stays
	const int32 Recent[] = { 0, 1, 2, 3, 4, 5, 6, 13 };
	for (uint32 Hash = 0; Hash < 24; ++Hash)
	{
		for (const int32 Double : { 3, 13 })
		{
			const int32 Other = WLCrowd::UnlikeNeighbours(Double, 12, Recent, Hash);
			TestTrue(TEXT("a double becomes another adult"), Other >= 7 && Other < 12);
		}
		TestEqual(TEXT("a new figure stays"), WLCrowd::UnlikeNeighbours(12, 12, Recent, Hash), 12);
	}
	TestEqual(TEXT("remembered of 12"), WLCrowd::RecentCount(12), 7);
	TestEqual(TEXT("remembered of 9"), WLCrowd::RecentCount(9), 5);
	TestEqual(TEXT("remembered of 2"), WLCrowd::RecentCount(2), 0);
	TestEqual(TEXT("two figures only: the drawn one stays"), WLCrowd::UnlikeNeighbours(1, 2, Recent, 5u), 1);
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
	// 110.2: the head turns further and faster, but not with a phone in front of it and little behind a shading hand
	TestTrue(TEXT("head limit"), FMath::IsNearlyEqual(WLCrowd::WatchYaw(0.f, 90.f, 1.f, WLCrowd::LookMaxDeg(WLCrowd::ELoop::Cheer)), 55.f));
	TestEqual(TEXT("photo: head stays"), WLCrowd::WatchYaw(0.f, 90.f, 1.f, WLCrowd::LookMaxDeg(WLCrowd::ELoop::Photo)), 0.f);
	TestTrue(TEXT("peer: head limit"), FMath::IsNearlyEqual(WLCrowd::WatchYaw(0.f, -90.f, 1.f, WLCrowd::LookMaxDeg(WLCrowd::ELoop::Peer)), -20.f));
	TestTrue(TEXT("head speed"), FMath::IsNearlyEqual(WLCrowd::Approach(0.f, 55.f, Dt, WLCrowd::LookDegPerS), 240.f * Dt));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdDensityTest, "Wattlands.Crowd.Density",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdDensityTest::RunTest(const FString& Parameters)
{
	// 113.1: the City's peaks: finish round the start line, plaza, sprint and climb of build_city()
	constexpr float Lap = 3070000.f;
	const FVector2f Peaks[] = { FVector2f(1.f - WLCrowd::FinishBeforeCm / Lap, 1.f + WLCrowd::FinishAfterCm / Lap),
		FVector2f(0.29f, 0.31f), FVector2f(0.56f, 0.62f), FVector2f(0.77f, 0.811f) };
	const float Ramp = 20000.f / Lap;
	for (const float Busy : { 0.f, 0.005f, 0.98f, 0.9999f, 0.3f, 0.56f, 0.6f, 0.8f, 0.811f })
	{
		TestEqual(FString::Printf(TEXT("dense at %.4f"), Busy), WLCrowd::Density(Busy, Peaks, Ramp), WLCrowd::PeakDensity);
	}
	for (const float Quiet : { 0.05f, 0.2f, 0.45f, 0.7f, 0.886f, 0.93f })
	{
		TestEqual(FString::Printf(TEXT("thin at %.2f"), Quiet), WLCrowd::Density(Quiet, Peaks, Ramp), WLCrowd::ThinDensity);
	}
	const float Half = WLCrowd::Density(0.31f + Ramp * 0.5f, Peaks, Ramp);
	TestTrue(TEXT("fades beside a peak"), Half > WLCrowd::ThinDensity && Half < WLCrowd::PeakDensity);

	// Over the lap no more people than before: full rows, a third of them from 0.6 to 0.95
	float Due = 0.f, People = 0.f, Before = 0.f;
	int32 Thin = 0;
	for (float D = 0.f; D < Lap; D += 1200.f)
	{
		const float Density = WLCrowd::Density(D / Lap, Peaks, Ramp);
		const bool bTaken = WLCrowd::TakeSlot(Due, Density);
		People += bTaken ? FMath::Max(1.f, Density) : 0.f;
		Thin += bTaken && D > 0.1f * Lap && D < 0.2f * Lap ? 1 : 0;
		Before += D > 0.6f * Lap && D < 0.95f * Lap ? 1.f / 3.f : 1.f;
	}
	TestTrue(FString::Printf(TEXT("%.0f of %.0f before"), People, Before), People < Before && People > Before * 0.6f);
	TestTrue(FString::Printf(TEXT("every third slot between the peaks: %d"), Thin), FMath::Abs(Thin - 85) <= 1);
	Due = 0.f;
	TestTrue(TEXT("a full row takes every slot"), WLCrowd::TakeSlot(Due, 1.f) && WLCrowd::TakeSlot(Due, 1.f));
	// 120.1: without peaks (density 1) the grade alone decides, inside a peak it does not matter
	TestTrue(TEXT("climb"), WLCrowd::ClimbOrPeak(1.f, 6.f, 6.f) && WLCrowd::ClimbOrPeak(WLCrowd::ThinDensity, 8.f, 6.f));
	TestFalse(TEXT("too flat, or no crowd wanted"), WLCrowd::ClimbOrPeak(1.f, 5.9f, 6.f) || WLCrowd::ClimbOrPeak(1.f, 8.f, 0.f));
	TestTrue(TEXT("a level peak"), WLCrowd::ClimbOrPeak(WLCrowd::PeakDensity, 0.f, 6.f));

	TestTrue(TEXT("finish"), WLCrowd::InFinish(0.f, Lap) && WLCrowd::InFinish(29900.f, Lap) && WLCrowd::InFinish(Lap - 79900.f, Lap));
	TestFalse(TEXT("not the finish"), WLCrowd::InFinish(30100.f, Lap) || WLCrowd::InFinish(Lap - 80100.f, Lap));
	// The pool hands over where the crowd is densest: one figure per metre on one stretch, one per 5 m elsewhere
	TArray<FVector> Places, Probes;
	for (int32 m = 0; m < 1000; ++m)
	{
		if ((m >= 400 && m < 600) || m % 5 == 0)
		{
			Places.Add(FVector(m * 100.0, 0.0, 0.0));
		}
		if (m % 100 == 0)
		{
			Probes.Add(FVector(m * 100.0, 0.0, 0.0));
		}
	}
	TestEqual(TEXT("48 figures within 24 to 25 m of the densest spot"), WLCrowd::HandOverCm(Places, Probes), 2400.f, 100.f);
	TestEqual(TEXT("a thin crowd uses the full reach"),
		WLCrowd::HandOverCm(MakeArrayView(Places).Left(80), MakeArrayView(Probes).Left(3)), WLCrowd::ReachCm);
	return true;
}

// 113.3: the people of a scene do not stand in each other, on the road or in the pedestrians' lane
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdSceneTest, "Wattlands.Crowd.Scene",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdSceneTest::RunTest(const FString& Parameters)
{
	const TConstArrayView<WLCrowd::FScenePerson> People = WLCrowd::Scene();
	int32 Dancers = 0, Photographers = 0;
	for (int32 i = 0; i < People.Num(); ++i)
	{
		const FVector2f At = People[i].At;
		Dancers += People[i].Loop == WLCrowd::ELoop::Dance ? 1 : 0;
		Photographers += People[i].Loop == WLCrowd::ELoop::Photo ? 1 : 0;
		TestTrue(FString::Printf(TEXT("%d within the keep-out"), i),
			FVector2f::Distance(At, FVector2f(0.f, WLCrowd::SceneMidCm)) + 5.f < WLCrowd::SceneRadiusCm);
		// The pedestrians walk at 195 cm, 15 cm either way; the kerb row starts at 100 cm
		TestTrue(FString::Printf(TEXT("%d clear of road and walkers"), i), At.Y >= 100.f && FMath::Abs(At.Y - 195.f) > 75.f);
		TestTrue(FString::Printf(TEXT("%d looks towards the road"), i), People[i].Face.Y < 0.f);
		for (int32 k = 0; k < i; ++k)
		{
			TestTrue(FString::Printf(TEXT("%d and %d apart"), k, i), FVector2f::Distance(At, People[k].At) > 100.f);
		}
	}
	TestTrue(TEXT("a group dances, two take pictures"), Dancers >= 3 && Photographers == 2);

	const TConstArrayView<WLCrowd::FScenePerson> Market = WLCrowd::MarketScene(); // 117.3
	for (int32 i = 0; i < Market.Num(); ++i)
	{
		const FVector2f At = Market[i].At;
		TestTrue(FString::Printf(TEXT("market %d within the keep-out"), i),
			FVector2f::Distance(At, FVector2f(0.f, WLCrowd::SceneMidCm)) + 5.f < WLCrowd::SceneRadiusCm);
		TestTrue(FString::Printf(TEXT("market %d clear of road and walkers"), i), At.Y >= 100.f && FMath::Abs(At.Y - 195.f) > 75.f);
		TestTrue(FString::Printf(TEXT("market %d in front of the counter"), i), At.Y < 470.f);
		for (int32 k = 0; k < i; ++k)
		{
			TestTrue(FString::Printf(TEXT("market %d and %d apart"), k, i), FVector2f::Distance(At, Market[k].At) >= 60.f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FWLCrowdAnimTest, "Wattlands.Crowd.Anim",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FWLCrowdAnimTest::RunTest(const FString& Parameters)
{
	// 110.2: UWLCrowdAnim on a real figure: it plays, fades and turns the head to the right for a positive angle
	const TCHAR* Dir = TEXT("/Game/People/people_male_anim/SkeletalMeshes/people_male_anim");
	const auto Path = [&](const TCHAR* Loop) { return FString::Printf(TEXT("%s%s.people_male_anim%s"), Dir, Loop, Loop); };
	USkeletalMesh* Mesh = LoadObject<USkeletalMesh>(nullptr, *Path(TEXT("")), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UAnimSequence* Clap = LoadObject<UAnimSequence>(nullptr, *Path(TEXT("_clap")), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UAnimSequence* Cheer = LoadObject<UAnimSequence>(nullptr, *Path(TEXT("_cheer")), nullptr, LOAD_NoWarn | LOAD_Quiet);
	if (!Mesh || !Clap || !Cheer)
	{
		AddInfo(TEXT("figures not imported, nothing to play"));
		return true;
	}
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	USkeletalMeshComponent* Figure = NewObject<USkeletalMeshComponent>(World->SpawnActor<AActor>());
	Figure->SetAnimInstanceClass(UWLCrowdAnim::StaticClass());
	Figure->RegisterComponentWithWorld(World);
	Figure->SetSkeletalMeshAsset(Mesh);
	UWLCrowdAnim* Anim = Cast<UWLCrowdAnim>(Figure->GetAnimInstance());
	TestNotNull(TEXT("the figure gets its anim instance"), Anim);
	if (Anim)
	{
		// The pose after Seconds, evaluated on this thread; the component stands at the origin unturned
		const auto Bone = [&](float Seconds, const TCHAR* Name)
		{
			Figure->TickAnimation(Seconds, false);
			Figure->RefreshBoneTransforms();
			return Figure->GetSocketTransform(Name);
		};
		const float Mid = Clap->GetPlayLength() * 0.5f;
		Anim->StartLoop(Clap, Mid, 1.f);
		const FTransform Head = Bone(0.f, TEXT("head")), Hand = Bone(0.f, TEXT("hand_r"));
		TestTrue(TEXT("not the reference pose: the hands are up to clap"), Hand.GetLocation().Z > 90.f && FMath::Abs(Hand.GetLocation().X) < 40.f);
		Anim->LookYaw = 50.f;
		const FQuat Turn = Bone(0.f, TEXT("head")).GetRotation() * Head.GetRotation().Inverse();
		TestTrue(FString::Printf(TEXT("the head turns 50 deg about the vertical: %s"), *Turn.Rotator().ToString()),
			Turn.Equals(FRotator(0.f, 50.f, 0.f).Quaternion(), 0.02f) || Turn.Equals(-FRotator(0.f, 50.f, 0.f).Quaternion(), 0.02f));
		TestTrue(TEXT("the hands stay"), Bone(0.f, TEXT("hand_r")).GetLocation().Equals(Hand.GetLocation(), 0.1f));
		Anim->LookYaw = 0.f;
		TestTrue(TEXT("half way through the loop"), FMath::IsNearlyEqual(Anim->Phase(), 0.5f, 0.01f));
		TestTrue(TEXT("the fade starts"), Anim->FadeTo(Cheer, Mid));
		TestFalse(TEXT("no second fade before the first is over"), Anim->FadeTo(Clap, 0.f));
		const float First = FVector::Dist(Bone(0.f, TEXT("hand_r")).GetLocation(), Hand.GetLocation());
		TestTrue(FString::Printf(TEXT("the fade starts at the old pose: %.1f cm"), First), First < 1.f);
		const float Raised = Bone(UWLCrowdAnim::FadeS, TEXT("hand_r")).GetLocation().Z;
		TestTrue(FString::Printf(TEXT("and ends in the cheer: %.0f cm up"), Raised), Raised > Hand.GetLocation().Z + 30.f);
		TestTrue(TEXT("the next fade may start"), Anim->FadeTo(Clap, 0.f));
	}
	GEngine->DestroyWorldContext(World);
	World->DestroyWorld(false);
	return true;
}

#endif
