#pragma once

#include "CoreMinimal.h"

// Equipment in the garage shop. The IDs live in the profile (OwnedGear, Equipped*).
enum class EWLGearSlot : uint8 { Frame, Wheels, Jersey, Helmet, Glasses, Shoes };

struct FWLGearItem
{
	const TCHAR* Id;
	const TCHAR* Name;
	int32 Price;        // watt points
	EWLGearSlot Slot;
	float Kg;           // frame and wheels: weight in kg
	float Aero;         // frame and wheels: factor on CdA, smaller is faster
	FLinearColor Color; // jersey, helmet, glasses, shoes
	// 20.3: jersey pattern in M_Jersey's dot grid: dots of DotColor on cells of Spacing (UV units) with
	// Radius in cell units (0.5 = the dots touch); Dots 0 keeps the jersey plain
	FLinearColor DotColor = FLinearColor(0.85f, 0.1f, 0.1f);
	float Dots = 0.f;
	float Spacing = 0.08f;
	float Radius = 0.25f;
};

namespace WLGear
{
	inline bool IsBike(EWLGearSlot Slot)
	{
		return Slot == EWLGearSlot::Frame || Slot == EWLGearSlot::Wheels;
	}

	// Default per slot; also the color when the config names an unknown item
	inline FWLGearItem Default(EWLGearSlot Slot)
	{
		switch (Slot)
		{
		case EWLGearSlot::Frame: return { TEXT("bike_standard"), TEXT("Standard-Rennrad"), 0, Slot, 5.0f, 1.000f, FLinearColor(0.66f, 0.58f, 0.42f) };
		case EWLGearSlot::Wheels: return { TEXT("wheels_standard"), TEXT("Standard-Laufräder"), 0, Slot, 3.0f, 1.000f, FLinearColor::White };
		case EWLGearSlot::Jersey: return { TEXT("kit_blau"), TEXT("Trikot Blau"), 0, Slot, 0.f, 1.f, FLinearColor(0.15f, 0.25f, 0.55f) };
		case EWLGearSlot::Helmet: return { TEXT("helm_weiss"), TEXT("Helm Weiß"), 0, Slot, 0.f, 1.f, FLinearColor(0.92f, 0.92f, 0.94f) };
		case EWLGearSlot::Glasses: return { TEXT("brille_schwarz"), TEXT("Brille Schwarz"), 0, Slot, 0.f, 1.f, FLinearColor(0.05f, 0.05f, 0.06f) };
		default: return { TEXT("schuhe_weiss"), TEXT("Schuhe Weiß"), 0, Slot, 0.f, 1.f, FLinearColor(0.92f, 0.92f, 0.94f) };
		}
	}

	inline const TArray<FWLGearItem>& Catalog()
	{
		static const TArray<FWLGearItem> Items = {
			// frames: weight and aero separate from the wheels
			{ TEXT("bike_standard"), TEXT("Standard-Rennrad"), 0, EWLGearSlot::Frame, 5.0f, 1.000f, FLinearColor(0.66f, 0.58f, 0.42f) },
			{ TEXT("bike_alu"), TEXT("Alu-Renner"), 500, EWLGearSlot::Frame, 4.6f, 0.995f, FLinearColor(0.45f, 0.47f, 0.50f) },
			{ TEXT("bike_carbon"), TEXT("Carbon-Renner"), 2000, EWLGearSlot::Frame, 4.0f, 0.985f, FLinearColor::White },
			{ TEXT("bike_aero"), TEXT("Aero-Renner"), 6000, EWLGearSlot::Frame, 3.9f, 0.970f, FLinearColor::White },
			// 20.1: own models from Scripts/make_bike_models.py, all with the same rig dimensions
			// 53.1: the time trial bike of the reference — white frame, black fork and cockpit (model parts)
			{ TEXT("bike_tt"), TEXT("Zeitfahrrad"), 9000, EWLGearSlot::Frame, 4.2f, 0.945f, FLinearColor(0.90f, 0.90f, 0.88f) },
			{ TEXT("bike_damen"), TEXT("Damenrad"), 900, EWLGearSlot::Frame, 5.4f, 1.020f, FLinearColor(0.25f, 0.55f, 0.42f) },
			{ TEXT("bike_trekking"), TEXT("Trekkingrad"), 1400, EWLGearSlot::Frame, 5.2f, 1.040f, FLinearColor(0.12f, 0.22f, 0.12f) },
			{ TEXT("bike_bmx"), TEXT("BMX"), 800, EWLGearSlot::Frame, 5.6f, 1.080f, FLinearColor(0.05f, 0.25f, 0.55f) },
			{ TEXT("wheels_standard"), TEXT("Standard-Laufräder"), 0, EWLGearSlot::Wheels, 3.0f, 1.000f, FLinearColor::White },
			{ TEXT("wheels_alu"), TEXT("Alu-Laufräder"), 400, EWLGearSlot::Wheels, 2.7f, 0.995f, FLinearColor::White },
			{ TEXT("wheels_carbon"), TEXT("Carbon-Laufräder"), 1500, EWLGearSlot::Wheels, 2.4f, 0.985f, FLinearColor::White },
			{ TEXT("wheels_deep"), TEXT("Hochprofil-Laufräder"), 5000, EWLGearSlot::Wheels, 2.2f, 0.970f, FLinearColor::White },
			// jerseys: the last four carry a dot pattern (M_Jersey); kit_gelb is the group leader's (8.5)
			{ TEXT("kit_blau"), TEXT("Trikot Blau"), 0, EWLGearSlot::Jersey, 0.f, 1.f, FLinearColor(0.15f, 0.25f, 0.55f) },
			{ TEXT("kit_schwarz"), TEXT("Trikot Schwarz"), 300, EWLGearSlot::Jersey, 0.f, 1.f, FLinearColor(0.06f, 0.06f, 0.07f) },
			{ TEXT("kit_rot"), TEXT("Trikot Rot"), 800, EWLGearSlot::Jersey, 0.f, 1.f, FLinearColor(0.65f, 0.05f, 0.05f) },
			{ TEXT("kit_weiss"), TEXT("Trikot Weiß"), 1500, EWLGearSlot::Jersey, 0.f, 1.f, FLinearColor(0.92f, 0.92f, 0.94f) },
			{ TEXT("kit_gelb"), TEXT("Trikot Gelb"), 1000, EWLGearSlot::Jersey, 0.f, 1.f, FLinearColor(0.95f, 0.78f, 0.12f) },
			{ TEXT("kit_tupfen"), TEXT("Trikot Tupfen"), 700, EWLGearSlot::Jersey, 0.f, 1.f, FLinearColor(0.92f, 0.92f, 0.94f),
				FLinearColor(0.75f, 0.06f, 0.08f), 1.f, 0.08f, 0.25f },
			{ TEXT("kit_punkte"), TEXT("Trikot Punkte"), 2000, EWLGearSlot::Jersey, 0.f, 1.f, FLinearColor(0.06f, 0.10f, 0.30f),
				FLinearColor(0.95f, 0.72f, 0.08f), 1.f, 0.045f, 0.30f },
			{ TEXT("kit_karo"), TEXT("Trikot Karo"), 3200, EWLGearSlot::Jersey, 0.f, 1.f, FLinearColor(0.92f, 0.92f, 0.94f),
				FLinearColor(0.10f, 0.18f, 0.50f), 1.f, 0.10f, 0.50f },
			{ TEXT("kit_neon"), TEXT("Trikot Neon"), 4500, EWLGearSlot::Jersey, 0.f, 1.f, FLinearColor(0.05f, 0.06f, 0.05f),
				FLinearColor(0.35f, 0.95f, 0.15f), 1.f, 0.06f, 0.35f },
			// helmet
			{ TEXT("helm_weiss"), TEXT("Helm Weiß"), 0, EWLGearSlot::Helmet, 0.f, 1.f, FLinearColor(0.92f, 0.92f, 0.94f) },
			{ TEXT("helm_schwarz"), TEXT("Helm Schwarz"), 200, EWLGearSlot::Helmet, 0.f, 1.f, FLinearColor(0.08f, 0.08f, 0.09f) },
			{ TEXT("helm_rot"), TEXT("Helm Rot"), 600, EWLGearSlot::Helmet, 0.f, 1.f, FLinearColor(0.65f, 0.05f, 0.05f) },
			{ TEXT("helm_blau"), TEXT("Helm Blau"), 600, EWLGearSlot::Helmet, 0.f, 1.f, FLinearColor(0.15f, 0.25f, 0.55f) },
			// glasses
			{ TEXT("brille_schwarz"), TEXT("Brille Schwarz"), 0, EWLGearSlot::Glasses, 0.f, 1.f, FLinearColor(0.05f, 0.05f, 0.06f) },
			{ TEXT("brille_weiss"), TEXT("Brille Weiß"), 150, EWLGearSlot::Glasses, 0.f, 1.f, FLinearColor(0.92f, 0.92f, 0.94f) },
			{ TEXT("brille_orange"), TEXT("Brille Orange"), 300, EWLGearSlot::Glasses, 0.f, 1.f, FLinearColor(0.9f, 0.35f, 0.05f) },
			// shoes
			{ TEXT("schuhe_weiss"), TEXT("Schuhe Weiß"), 0, EWLGearSlot::Shoes, 0.f, 1.f, FLinearColor(0.92f, 0.92f, 0.94f) },
			{ TEXT("schuhe_schwarz"), TEXT("Schuhe Schwarz"), 200, EWLGearSlot::Shoes, 0.f, 1.f, FLinearColor(0.07f, 0.07f, 0.08f) },
			{ TEXT("schuhe_rot"), TEXT("Schuhe Rot"), 400, EWLGearSlot::Shoes, 0.f, 1.f, FLinearColor(0.65f, 0.05f, 0.05f) },
		};
		return Items;
	}

	inline const FWLGearItem* Find(const FString& Id)
	{
		for (const FWLGearItem& Item : Catalog())
		{
			if (Id == Item.Id)
			{
				return &Item;
			}
		}
		return nullptr;
	}

	// 20.1: model stem under /Game/Bikes per frame (Scripts/make_bike_models.py); without the model the bike
	// keeps its primitive shapes. Carbon and aero share the Aeroad model, standard and alu their own.
	inline FString BikeModel(const FString& FrameId)
	{
		if (FrameId == TEXT("bike_standard"))
		{
			return TEXT("bike_steel");
		}
		if (FrameId == TEXT("bike_alu") || FrameId == TEXT("bike_tt") || FrameId == TEXT("bike_bmx")
			|| FrameId == TEXT("bike_damen") || FrameId == TEXT("bike_trekking"))
		{
			return FrameId; // catalog id and model stem are the same for these
		}
		return TEXT("bike_aeroad");
	}

	// A bot's frame, wheels or jersey, picked from the catalog by its name (20.2/20.3): the same name always
	// gets the same item, and a field of bots ends up on different bikes and kits. Pacer groups take theirs
	// in a fixed order instead, and group riders copy their leader's jersey, so a group stays in one kit.
	inline FString BotItem(const FString& Name, EWLGearSlot Slot)
	{
		TArray<FString> Ids;
		for (const FWLGearItem& Item : Catalog())
		{
			if (Item.Slot == Slot)
			{
				Ids.Add(Item.Id);
			}
		}
		return Ids.Num() > 0 ? Ids[GetTypeHash(Name) % Ids.Num()] : Default(Slot).Id;
	}

	// 38.12: ten skin tones, one table for the garage, the bots and (38.13) the network, so a tone carries the same
	// index everywhere. 100.2: measured albedo in linear light, no longer the Monk swatches: those are a
	// perception scale and read yellow-orange as albedo (hue 32-40 deg against 19-31 deg for real skin).
	// Log-interpolated along skin types I-VI of physicallybased.info (CC0, CREDITS); 1 is type I, 10 type VI
	inline const TArray<FLinearColor>& SkinTones()
	{
		static const TArray<FLinearColor> Tones = {
			FLinearColor(0.847f, 0.638f, 0.552f), FLinearColor(0.820f, 0.548f, 0.427f),
			FLinearColor(0.777f, 0.479f, 0.347f), FLinearColor(0.677f, 0.450f, 0.344f),
			FLinearColor(0.575f, 0.375f, 0.277f), FLinearColor(0.472f, 0.262f, 0.162f),
			FLinearColor(0.378f, 0.197f, 0.111f), FLinearColor(0.297f, 0.155f, 0.084f),
			FLinearColor(0.170f, 0.091f, 0.043f), FLinearColor(0.090f, 0.050f, 0.020f) };
		return Tones;
	}

	// 38.12: hair colours for the tint of Rider_Hair (M_RiderHair); the female and the short-haired bots both
	// wear it, so a field shows dark, blond and red heads instead of one
	inline const TArray<FLinearColor>& HairColors()
	{
		static const TArray<FLinearColor> Colors = {
			FLinearColor(0.020f, 0.016f, 0.014f), FLinearColor(0.075f, 0.040f, 0.020f),
			FLinearColor(0.550f, 0.380f, 0.140f), FLinearColor(0.320f, 0.090f, 0.030f) };
		return Colors;
	}

	inline const TCHAR* HairColorName(int32 Index)
	{
		static const TCHAR* Names[] = { TEXT("Schwarz"), TEXT("Braun"), TEXT("Blond"), TEXT("Rot") };
		return Names[Index >= 0 && Index < (int32)UE_ARRAY_COUNT(Names) ? Index : 0];
	}

	// 38.12: one figure per rider model (Scripts/make_rider_model.py builds both from the same generator)
	inline const TCHAR* FigureName(int32 Index)
	{
		return Index == 1 ? TEXT("Fahrerin") : TEXT("Fahrer");
	}

	// 38.12: short hair or the ponytail down the back; the TT helmet tucks it in either way
	inline const TCHAR* HairstyleName(int32 Index)
	{
		return Index == 1 ? TEXT("Zopf") : TEXT("Kurz");
	}

	// 38.11: what makes a bot's rider its own — figure, skin, hair, helmet, glasses, shoes, build and
	// posture, all from its seed. Builds of 0.94-1.05 times the figure and a tilted torso turn a field
	// into different people.
	struct FWLBotLook
	{
		FLinearColor Skin;
		FLinearColor Helmet;
		FLinearColor Glasses;
		FLinearColor Shoes;
		FLinearColor Hair = FLinearColor(0.075f, 0.040f, 0.020f);
		uint8 Figure = 0;    // 0 male, 1 female (rider_<figure>_<lod>.glb)
		uint8 Hairstyle = 0; // 0 short, 1 ponytail
		float Scale = 1.f;    // build of the figure, 0.94-1.05
		float TorsoDeg = 0.f; // posture streak added to the seated torso angle, -4-4 degrees (concept 3.2)
		// 129.5: shorts and socks, eyes, and the jersey's print: alpha 0 a darker shade of the cloth, 1 the colour
		FLinearColor Shorts, Socks, Iris, Print;
		float PrintAmount = 1.f; // 0 a plain jersey
		float Sleeves = 0.f;     // 1 the sleeves in the print's colour
	};

	inline FWLBotLook BotLook(const FString& Seed)
	{
		FRandomStream Rng(int32(GetTypeHash(Seed)));
		FWLBotLook Look;
		Look.Figure = Rng.FRand() < 0.4f ? 1 : 0;
		// Long hair goes mostly with the female figure, but a few male bots wear it too
		Look.Hairstyle = Look.Figure ? (Rng.FRand() < 0.8f ? 1 : 0) : (Rng.FRand() < 0.1f ? 1 : 0);
		Look.Hair = HairColors()[Rng.RandRange(0, HairColors().Num() - 1)];
		Look.Skin = SkinTones()[Rng.RandRange(0, SkinTones().Num() - 1)];
		auto Gear = [&](EWLGearSlot Slot)
		{
			// The slot goes into the seed too: glasses and shoes both have three items, and the same hash
			// would otherwise always pick the same index for both
			const FString ItemSeed = FString::Printf(TEXT("%s %d"), *Seed, int32(Slot));
			const FWLGearItem* Item = Find(BotItem(ItemSeed, Slot));
			return Item ? Item->Color : Default(Slot).Color;
		};
		Look.Helmet = Gear(EWLGearSlot::Helmet);
		Look.Glasses = Gear(EWLGearSlot::Glasses);
		Look.Shoes = Gear(EWLGearSlot::Shoes);
		Look.Scale = Rng.FRandRange(0.94f, 1.05f);
		Look.TorsoDeg = Rng.FRandRange(-4.f, 4.f);
		// 129.5: drawn last, so every rider keeps the look it had
		static const FLinearColor Shorts[] = { { 0.012f, 0.018f, 0.045f }, { 0.012f, 0.012f, 0.013f }, { 0.045f, 0.047f, 0.052f }, { 0.040f, 0.012f, 0.016f } };
		static const FLinearColor Socks[] = { { 0.80f, 0.80f, 0.82f }, { 0.015f, 0.022f, 0.06f }, { 0.02f, 0.02f, 0.02f }, { 0.55f, 0.05f, 0.05f }, { 0.10f, 0.30f, 0.45f } };
		static const FLinearColor Irises[] = { { 0.10f, 0.055f, 0.025f }, { 0.10f, 0.055f, 0.025f }, { 0.09f, 0.20f, 0.34f }, { 0.10f, 0.17f, 0.09f }, { 0.20f, 0.23f, 0.25f } };
		static const FLinearColor Prints[] = { { 0.f, 0.f, 0.f, 0.f }, { 0.85f, 0.85f, 0.87f, 1.f }, { 0.02f, 0.02f, 0.025f, 1.f }, { 0.55f, 0.05f, 0.05f, 1.f }, { 0.05f, 0.20f, 0.40f, 1.f } };
		auto Pick = [&](const auto& From) { return From[Rng.RandRange(0, UE_ARRAY_COUNT(From) - 1)]; };
		Look.Shorts = Pick(Shorts);
		Look.Socks = Pick(Socks);
		Look.Iris = Pick(Irises);
		Look.Print = Pick(Prints);
		Look.PrintAmount = Rng.FRand() < 0.7f ? 1.f : 0.f;
		Look.Sleeves = Rng.FRand() < 0.4f ? 1.f : 0.f;
		return Look;
	}

	// 38.13: what makes a rider's body its own, as eight bytes on the wire (WLNet::FRiderInfo). Indices, not
	// colours: a tone keeps its index everywhere (38.12); the colour behind it is the same within a build only (100.2).
	// The three gear indices count within their slot's catalogue order, not in the whole catalogue.
	struct FLook
	{
		uint8 Figure = 0;    // 0 male, 1 female (rider_<figure>_<lod>.glb)
		uint8 Skin = 4;      // SkinTones()
		uint8 Hairstyle = 0; // 0 short, 1 ponytail
		uint8 HairColor = 1; // HairColors()
		uint8 GlassesOn = 1; // 0 takes the glasses off
		uint8 Helmet = 0;    // index in the Helmet slot
		uint8 Glasses = 0;   // index in the Glasses slot
		uint8 Shoes = 0;     // index in the Shoes slot
	};

	// Index of an item within its slot's catalogue order; 0 (the slot's default) for an unknown id
	inline uint8 SlotIndex(EWLGearSlot Slot, const FString& Id)
	{
		uint8 Index = 0;
		for (const FWLGearItem& Item : Catalog())
		{
			if (Item.Slot != Slot)
			{
				continue;
			}
			if (Id == Item.Id)
			{
				return Index;
			}
			++Index;
		}
		return 0;
	}

	// The item at that index within the slot; nullptr if the slot holds nothing there
	inline const FWLGearItem* SlotItem(EWLGearSlot Slot, uint8 Index)
	{
		uint8 At = 0;
		for (const FWLGearItem& Item : Catalog())
		{
			if (Item.Slot == Slot)
			{
				if (At == Index)
				{
					return &Item;
				}
				++At;
			}
		}
		return nullptr;
	}

	// 38.13: a look from the wire is only worth what its build knows. Every index outside its table becomes
	// the default of that part: male figure, skin 4, short hair, brown, glasses on, the slot's first item.
	// Both the sender and the receiver clamp, so a foreign or broken datagram never indexes past a table.
	inline FLook ClampLook(const FLook& In)
	{
		FLook Out;
		if (In.Figure <= 1) { Out.Figure = In.Figure; }
		if (In.Skin < uint8(SkinTones().Num())) { Out.Skin = In.Skin; }
		if (In.Hairstyle <= 1) { Out.Hairstyle = In.Hairstyle; }
		if (In.HairColor < uint8(HairColors().Num())) { Out.HairColor = In.HairColor; }
		Out.GlassesOn = In.GlassesOn ? 1 : 0;
		if (SlotItem(EWLGearSlot::Helmet, In.Helmet)) { Out.Helmet = In.Helmet; }
		if (SlotItem(EWLGearSlot::Glasses, In.Glasses)) { Out.Glasses = In.Glasses; }
		if (SlotItem(EWLGearSlot::Shoes, In.Shoes)) { Out.Shoes = In.Shoes; }
		return Out;
	}
}
