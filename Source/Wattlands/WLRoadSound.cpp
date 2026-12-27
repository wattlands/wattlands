// 108.3: the places of a world that are heard (WLAmbience.h): read from what AWLRoad has built, nothing is added
#include "WLRoad.h"

#include "WLAmbience.h"
#include "WLCrowd.h"
#include "WLDayNight.h"
#include "WLProfile.h"
#include "WLWeather.h"
#include "Components/SplineComponent.h"
#include "Components/StaticMeshComponent.h"

bool AWLRoad::IsUnderRoof(int32 Edge, float EdgeDistanceCm) const
{
	if (!Spline || !EdgePaths.IsValidIndex(Edge) || EdgePaths[Edge].Spline != Spline.Get() || bNetworkMode)
	{
		return false; // tunnel and gallery stand on the lap only
	}
	const float LapCm = EdgePaths[Edge].SplineCm(EdgeDistanceCm);
	if (bStation) // 124: the glass tube of the second dive
	{
		return StationDivesCm.Num() > 1 && LapCm > StationDivesCm[1].X && LapCm < StationDivesCm[1].Y;
	}
	const float Along = MirrorToAscent(LapCm) - MirrorToAscent(GalleryFraction * Spline->GetSplineLength());
	return IsInTunnel(LapCm)
		|| (GalleryLengthM > 0.f && Along > 0.f && Along < (GalleryLengthM + UnderpassLengthM) * 100.f);
}

void AWLRoad::SoundPlaces(const FVector& Rider, int32 Edge, float EdgeDistanceCm, TArray<WLAmbience::FPlace>& Out) const
{
	using namespace WLAmbience;
	if (!Spline)
	{
		return;
	}
	const FTransform& ToWorld = GetActorTransform();
	const FVector Here = ToWorld.InverseTransformPosition(Rider);
	const float Length = Spline->GetSplineLength();
	// The nearest candidate per kind, dropped beyond its reach
	FVector Best[NumLoops];
	float BestSq[NumLoops];
	float Gain[NumLoops];
	for (int32 i = FirstPlace; i < NumLoops; ++i)
	{
		BestSq[i] = FMath::Square(PlaceDef(i).FarCm);
		Gain[i] = 0.f;
	}
	const auto Offer = [&](ELoop Loop, const FVector& At, float Loudness = 1.f)
	{
		const int32 i = static_cast<int32>(Loop);
		const float Sq = FVector::DistSquared(At, Here);
		if (Sq < BestSq[i])
		{
			BestSq[i] = Sq;
			Best[i] = At;
			Gain[i] = Loudness;
		}
	};
	const auto Beside = [&](float D, float RightCm)
	{
		return Spline->GetLocationAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local)
			+ Spline->GetRightVectorAtDistanceAlongSpline(D, ESplineCoordinateSpace::Local).GetSafeNormal2D() * RightCm;
	};

	if (bStation) // 124
	{
		for (const FVector& Reactor : StationReactors)
		{
			Offer(ELoop::Reactor, Reactor);
		}
		if (StationShip && StationDockStart >= 0.f)
		{
			Offer(ELoop::Ship, StationShip->GetRelativeLocation());
		}
	}

	// 118.1: the sea of the Ice world is a frozen lake, no surf; 118.4: its ice booms now and then
	const bool bFrozen = GetWorld() && GetWorld()->GetMapName().Contains(TEXT("Ice"));
	if (bNetworkMode ? !LandField.IsEmpty() : SeaClearanceM > 0.f && CoastX.Num() > 1)
	{
		const ELoop Shore = bFrozen ? ELoop::IceLake : ELoop::Sea;
		FVector2D P(Here);
		if (ToWaterline([this](const FVector2D& At) { return CoastDistance(At); }, P, PlaceDef(static_cast<int32>(Shore)).FarCm))
		{
			Offer(Shore, FVector(P, 0.f));
		}
	}

	if (RiverWidthM > 0.f && Length > 0.f)
	{
		// Along the river beside the rider, before and after it its end
		if (EdgePaths.IsValidIndex(Edge) && EdgePaths[Edge].Spline == Spline.Get())
		{
			const float D = FMath::Clamp(EdgePaths[Edge].SplineCm(EdgeDistanceCm), RiverStartFraction * Length, RiverEndFraction * Length);
			Offer(bCanal ? ELoop::Harbor : ELoop::River, Beside(D, RiverOffsetM * 100.f)); // 117.3: a canal laps, it does not run
		}
		if (WaterfallRock)
		{
			Offer(ELoop::Waterfall, Beside(RiverEndFraction * Length, RiverOffsetM * 100.f)); // as AddWaterfall
		}
	}
	if (bRiverCrossing)
	{
		Offer(ELoop::River, CrossingCenter);
	}
	for (const FVector& Spot : StreamSpots) // 122
	{
		Offer(ELoop::River, Spot);
	}

	for (const FWLHarborSpot& Spot : HarborSpots)
	{
		Offer(ELoop::Harbor, FVector(Spot.Centre.X, Spot.Centre.Y, 0.f));
	}
	if (HarborFraction >= 0.f && !bNetworkMode)
	{
		Offer(ELoop::Harbor, Beside(HarborFraction * Length, (HarborNearCm() + HarborFarCm()) * 0.5f));
	}

	if (bNeonWorld) // 117.4
	{
		for (const FSceneSpot& Scene : SceneSpots)
		{
			Offer(ELoop::Market, Scene.Edge + Scene.Out * WLCrowd::SceneMidCm);
		}
		for (const FVector& Sign : NeonHumSpots)
		{
			Offer(ELoop::Hum, Sign);
		}
		for (const FVector& Sign : NeonBarSpots)
		{
			Offer(ELoop::Bar, Sign);
		}
		// Only while it runs. ponytail: the train of the City stays silent; drop bNeonWorld here to let it be heard there too
		if (bTrainMoves && RailCars.Num() > 1 && RailCars[1]->IsVisible()) // hidden beyond 1 km, and then it stands where it was last
		{
			Offer(ELoop::Train, RailCars[1]->GetRelativeLocation());
		}
	}

	// Spectators: the middle of those within 50 m; a dozen are a full crowd, a single one hardly cheers. CrowdPlaces
	// also holds the passers-by, and a world that has nobody else (Neon) has nobody to cheer
	if (bRaceCourse || SpectatorGradePct > 0.f)
	{
		FVector Sum = FVector::ZeroVector;
		int32 People = 0;
		for (const FVector& Person : CrowdPlaces)
		{
			if (FVector::DistSquared(Person, Here) < FMath::Square(5000.f))
			{
				Sum += Person;
				++People;
			}
		}
		if (People >= 2)
		{
			Offer(ELoop::Crowd, Sum / People, FMath::Min(1.f, FMath::Sqrt(People / 12.f)));
		}
	}

	// 121.5: the places of the Villages. At night the bell strikes softly and the yards sleep; the market uses the crowd,
	// quiet, and nearly silent in the rain
	if (!SoundSites.IsEmpty())
	{
		const float Day = 1.f - WLDayNight::CurrentNight();
		const bool bRain = WLWeather::Wetness(WLWeather::EffectiveMode(UWLProfile::Get().Weather)) > 0.5f;
		for (const FWLPathSite& Site : SoundSites)
		{
			FVector At;
			if (SitePoint(Site, At))
			{
				Offer(Site.Kind == 0 ? ELoop::ChurchBell : Site.Kind == 1 ? ELoop::Rooster : ELoop::Crowd, At, WLAmbience::SiteGain(Site.Kind, Day, bRain));
			}
		}
	}

	// Kind is EAnimal in WLRoadLife.cpp: 0 = monkey, 3 = camel; the others are silent
	for (const FAnimal& Animal : Animals)
	{
		if ((Animal.Kind == 0 || Animal.Kind == 3) && !Animal.Parts.IsEmpty() && Animal.Parts[0])
		{
			Offer(Animal.Kind == 0 ? ELoop::Monkeys : ELoop::Camel,
				ToWorld.InverseTransformPosition(Animal.Parts[0]->GetComponentLocation()));
		}
	}

	for (const FTransform& Camel : CamelPlaces) // 123.4
	{
		Offer(ELoop::Camel, Camel.GetLocation());
	}

	for (int32 i = FirstPlace; i < NumLoops; ++i)
	{
		if (Gain[i] > 0.f)
		{
			Out.Add({ static_cast<ELoop>(i), ToWorld.TransformPosition(Best[i]), Gain[i] });
		}
	}
}
