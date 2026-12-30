#include "WLSettings.h"
#include "WLProfile.h"
#include "Misc/Paths.h"

namespace
{
	// 54.10: keys match case-sensitively. FString's own hash and == ignore case, so "aus" (the device badge)
	// overwrote "Aus" and the HUD page read "‹ off ›" next to "‹ On ›"; "noch {0}" and "automatisch" did the
	// same to their capitalised twins
	struct FCaseSensitiveKeys : BaseKeyFuncs<TPair<FString, FString>, FString, false>
	{
		static const FString& GetSetKey(const TPair<FString, FString>& Element) { return Element.Key; }
		static bool Matches(const FString& A, const FString& B) { return A.Equals(B, ESearchCase::CaseSensitive); }
		static uint32 GetKeyHash(const FString& Key) { return FCrc::StrCrc32(*Key); }
	};
	using FTable = TMap<FString, FString, FDefaultSetAllocator, FCaseSensitiveKeys>;

	// German is the key, English the translation. UI texts only; data
	// (routes, workouts, badges, equipment) stays as written.
	const FTable& English()
	{
		static const FTable Map = {
			// Menus
			{ TEXT("Welt"), TEXT("World") },
			{ TEXT("Route"), TEXT("Route") },
			{ TEXT("Gewicht"), TEXT("Weight") },
			{ TEXT("Maximaler Puls"), TEXT("Maximum heart rate") },
			{ TEXT("Strava: deine API-App ist inaktiv (Strava verlangt ein Abo)"), TEXT("Strava: your API app is inactive (Strava requires a subscription)") },
			{ TEXT("ohne Upload-Recht – bei Strava den Haken „Aktivitäten hochladen“ setzen"), TEXT("without upload permission – tick “Upload activities” on Strava") },
			{ TEXT("FTP-Test"), TEXT("FTP test") },
			{ TEXT("Workout"), TEXT("Workout") },
			{ TEXT("Trainingsplan"), TEXT("Training plan") },
			{ TEXT("Jetzt fahren"), TEXT("Ride now") },
			{ TEXT("Sammlung"), TEXT("Collection") },
			{ TEXT("System"), TEXT("System") },
			{ TEXT("Routen"), TEXT("Routes") },
			{ TEXT("Bibliothek"), TEXT("Library") },
			{ TEXT("Weitere"), TEXT("Other") }, // 19.2: workouts without a category tag
			{ TEXT("Nächste Einheit"), TEXT("Next unit") },
			{ TEXT("Trainer"), TEXT("Trainer") },
			{ TEXT("Garage"), TEXT("Garage") },
			{ TEXT("Zusammenfassung"), TEXT("Summary") },
			{ TEXT("Level {0} · {1} Watt-Punkte"), TEXT("Level {0} · {1} watt points") },
			{ TEXT("{0} Watt-Punkte"), TEXT("{0} watt points") },
			{ TEXT("Sensoren"), TEXT("Sensors") },
			{ TEXT("Anzeige"), TEXT("Display") },
			// Mode pages (18.4)
			{ TEXT("Suche: {0}   Backspace: löschen   Esc: Suche leeren"),
				TEXT("Search: {0}   Backspace: delete   Esc: clear search") },
			{ TEXT("{0}\nSuche: {1}   Backspace: löschen   Esc: Suche leeren   Enter: Welt wählen"),
				TEXT("{0}\nSearch: {1}   Backspace: delete   Esc: clear search   Enter: choose the world") },
			{ TEXT("Esc/M: zurück"), TEXT("Esc/M: back") },
			{ TEXT("Kein Workout passt"), TEXT("No workout matches") },
			{ TEXT("Feld"), TEXT("Field") },
			{ TEXT("Ablauf"), TEXT("How it runs") },
			{ TEXT("Anzahl"), TEXT("Count") },
			{ TEXT("Stärke"), TEXT("Strength") },
			{ TEXT("Bot"), TEXT("bot") },
			{ TEXT("Bots"), TEXT("bots") },
			{ TEXT("deine Leistung"), TEXT("your power") },
			{ TEXT("eine Runde"), TEXT("one lap") },
			{ TEXT("{0} s Countdown"), TEXT("{0} s countdown") },
			{ TEXT("Enter: Welt wählen   Tippen: suchen   Esc: zurück"), TEXT("Enter: choose the world   Type: search   Esc: back") },
			{ TEXT("{0}\nEnter: Welt wählen   Tippen: suchen   Esc: zurück"), TEXT("{0}\nEnter: choose the world   Type: search   Esc: back") },
			// Workout tiles (24.9)
			{ TEXT("Links/rechts: Kategorie   Enter: Welt wählen   Tippen: suchen   Esc: zurück"),
				TEXT("Left/right: category   Enter: choose the world   Type: search   Esc: back") },
			{ TEXT("{0}\nLinks/rechts: Kategorie   Enter: Welt wählen   Tippen: suchen   Esc: zurück"),
				TEXT("{0}\nLeft/right: category   Enter: choose the world   Type: search   Esc: back") },
			{ TEXT("Keine Workouts gefunden"), TEXT("No workouts found") },
			{ TEXT("{0} Einheiten"), TEXT("{0} sessions") },
			{ TEXT("Rennen starten"), TEXT("Start race") },
			// 92.8: the race start line is a format string, so its skeleton needs a key too ("Du", "Bots",
			// "Bot" are translated before they go in)
			{ TEXT("{0} + {1} {2} · {3}–{4} W/kg"), TEXT("{0} + {1} {2} · {3}–{4} W/kg") },
			{ TEXT("{0} + 1 {1} · {2} W/kg"), TEXT("{0} + 1 {1} · {2} W/kg") },
			{ TEXT("Gruppenfahrt starten"), TEXT("Start group ride") },
			{ TEXT("Mitfahrer"), TEXT("Riders") },
			{ TEXT("drei, nebeneinander"), TEXT("three, side by side") },
			{ TEXT("Warten"), TEXT("Waiting") },
			{ TEXT("hält, wenn du mehr als 40 m zurückliegst"), TEXT("waits when you are more than 40 m behind") },
			{ TEXT("Tests"), TEXT("Tests") },
			{ TEXT("20 min · Rampe"), TEXT("20 min · ramp") },
			{ TEXT("20 min · Zeitfahren"), TEXT("20 min · time trial") },
			{ TEXT("Jede Minute 20 Watt mehr, bis du aussteigst. Die FTP ist 75 % der besten Minute."),
				TEXT("20 watts more every minute until you stop. FTP is 75 % of your best minute.") },
			{ TEXT("20 Minuten frei fahren, so gleichmäßig wie möglich. Die FTP ist 95 % des Schnitts."),
				TEXT("Ride 20 minutes as evenly as you can. FTP is 95 % of the average.") },
			{ TEXT("Welt & Grafik"), TEXT("World & graphics") },
			{ TEXT("Tab: Reiter   Links/rechts: ändern   Esc/M: zurück"),
				TEXT("Tab: switch tabs   Left/right: change   Esc/M: back") },
			{ TEXT("{0}\nTab: Reiter   Links/rechts: ändern   Esc/M: zurück"),
				TEXT("{0}\nTab: switch tabs   Left/right: change   Esc/M: back") },
			{ TEXT("Weiter ohne Geräte"), TEXT("Continue without devices") },
			{ TEXT("Grafik"), TEXT("Graphics") },
			{ TEXT("Einstellungen"), TEXT("Settings") },
			{ TEXT("Trainer-Schwierigkeit"), TEXT("Trainer difficulty") },
			{ TEXT("Lenken"), TEXT("Steering") },
			{ TEXT("Selbst"), TEXT("By hand") },
			{ TEXT("Abzweigung: an den rechten Rand"), TEXT("Turn: ride to the right edge") },
			{ TEXT("Abzweigung: links halten"), TEXT("Turn: keep left") },
			{ TEXT("Zonen"), TEXT("Zones") },
			{ TEXT("Kehre {0} von {1} · noch {2} hm"), TEXT("Hairpin {0} of {1} · {2} m to climb") },
			{ TEXT("Rennen"), TEXT("Race") },
			{ TEXT("Rennen beendet"), TEXT("Race finished") },
			{ TEXT("Rennfahrer {0}"), TEXT("Racer {0}") },
			{ TEXT("Du"), TEXT("You") },
			{ TEXT("Los!"), TEXT("Go!") },
			{ TEXT("Noch {0}"), TEXT("{0} to go") },
			{ TEXT("noch {0}"), TEXT("{0} to go") },
			{ TEXT("Platz {0} von {1}"), TEXT("Place {0} of {1}") },
			{ TEXT("‹ {0} von {1} ›"), TEXT("‹ {0} of {1} ›") },
			{ TEXT("Ziel: Platz {0} von {1} · {2}"), TEXT("Finish: place {0} of {1} · {2}") },
			{ TEXT("Ziel erreicht – die Zeit kommt vom Server."), TEXT("Finished – the time comes from the server.") },
			{ TEXT("Warte auf den Server …"), TEXT("Waiting for the server …") },
			{ TEXT("Abo abschließen"), TEXT("Subscribe") },
			{ TEXT("Konto: einen Moment …"), TEXT("Account: one moment …") },
			{ TEXT("Konto: angelegt, bitte anmelden"), TEXT("Account: created, please log in") },
			{ TEXT("Konto: E-Mail ist schon vergeben"), TEXT("Account: this e-mail is already taken") },
			{ TEXT("Konto: E-Mail oder Passwort zu kurz (8 Zeichen)"), TEXT("Account: e-mail or password too short (8 characters)") },
			{ TEXT("Konto: Server ausgelastet, bitte gleich noch einmal"), TEXT("Account: server busy, please try again shortly") },
			{ TEXT("Konto: Server nicht erreichbar"), TEXT("Account: server not reachable") },
			{ TEXT("Konto: E-Mail oder Passwort falsch"), TEXT("Account: wrong e-mail or password") },
			{ TEXT("Konto: Zugangsdaten nur über HTTPS oder localhost"), TEXT("Account: credentials only over HTTPS or localhost") },
			{ TEXT("Konto: Anmeldung abgelaufen, bitte neu anmelden"), TEXT("Account: login expired, please log in again") },
			{ TEXT("Konto: angemeldet, noch nicht freigeschaltet"), TEXT("Account: logged in, not activated yet") },
			{ TEXT("Konto: freigeschaltet bis {0}"), TEXT("Account: active until {0}") },
			{ TEXT("Konto: freigeschaltet"), TEXT("Account: active") },
			{ TEXT("Konto: gesperrt"), TEXT("Account: locked") },
			{ TEXT("Konto: schon freigeschaltet"), TEXT("Account: already active") },
			{ TEXT("Konto: bitte zuerst anmelden"), TEXT("Account: please log in first") },
			{ TEXT("Konto: kein Abo-Angebot vom Server"), TEXT("Account: the server offers no subscription") },
			{ TEXT("Konto: der Server schickt keinen sicheren Abo-Link"), TEXT("Account: the server sent no secure subscription link") },
			{ TEXT("Konto: Kasse im Browser geöffnet"), TEXT("Account: checkout opened in the browser") },
			{ TEXT("Verbindung zum Server verloren – Rennen beendet."), TEXT("Connection to the server lost – race over.") },
			{ TEXT("Gruppenfahrt"), TEXT("Group ride") },
			{ TEXT("Gruppenleiter"), TEXT("Group leader") },
			{ TEXT("Mitfahrer {0}"), TEXT("Rider {0}") },
			{ TEXT("Fahrer in der Nähe"), TEXT("Riders nearby") },
			{ TEXT("Fahrten"), TEXT("Rides") },
			{ TEXT("Historie und Umfang"), TEXT("history and volume") },
			{ TEXT("Diese Woche"), TEXT("This week") },
			{ TEXT("Dieser Monat"), TEXT("This month") },
			{ TEXT("Gesamt"), TEXT("All time") },
			{ TEXT("eine Fahrt"), TEXT("one ride") },
			{ TEXT("{0} Fahrten"), TEXT("{0} rides") },
			{ TEXT("Noch keine Fahrt aufgezeichnet"), TEXT("No rides recorded yet") },
			{ TEXT("Enter: zu Strava hochladen   Mausrad/Bild: blättern   Esc/M: zurück"), TEXT("Enter: upload to Strava   Wheel/Page: scroll   Esc/M: back") },
			{ TEXT("Mausrad/Bild: blättern   Esc/M: zurück"), TEXT("Wheel/Page: scroll   Esc/M: back") },
			{ TEXT("Deine letzten Fahrten: ansehen oder zu Strava hochladen."), TEXT("Your recent rides: view them or upload them to Strava.") },
			{ TEXT("Deine letzten Fahrten."), TEXT("Your recent rides.") },
			// Start flow (24.2): devices, mode, world, route
			{ TEXT("Modus"), TEXT("Mode") },
			{ TEXT("Strecken"), TEXT("Routes") },
			{ TEXT("Alles bereit?"), TEXT("All set?") },
			{ TEXT("Wie willst du fahren?"), TEXT("How do you want to ride?") },
			{ TEXT("Wähle deine Welt"), TEXT("Choose your world") },
			{ TEXT("Keine Welt geladen"), TEXT("No world loaded") },
			{ TEXT("Verbinde deine Geräte – oder starte direkt im Testmodus."), TEXT("Connect your devices – or start straight in test mode.") },
			{ TEXT("Freie Fahrt, Workout, FTP-Test, Rennen oder Gruppenfahrt – der Modus bestimmt, was auf der Strecke passiert."), TEXT("Free ride, workout, FTP test, race or group ride – the mode decides what happens on the route.") },
			// Mode cards (24.3)
			{ TEXT("Ohne Vorgabe über die Runde – Pacer-Gruppen fahren immer mit."), TEXT("No targets round the loop – pacer groups always ride along.") },
			{ TEXT("Strukturierte Einheit aus der Bibliothek, im ERG-Modus."), TEXT("Structured session from the library, in ERG mode.") },
			// Page head of the workout picker (24.9)
			{ TEXT("Schritt 1 · Geräte"), TEXT("Step 1 · Devices") },
			{ TEXT("Schritt 2 · Modus"), TEXT("Step 2 · Mode") },
			{ TEXT("Schritt 3 · Welt"), TEXT("Step 3 · World") },
			{ TEXT("Schritt 4 · Strecke"), TEXT("Step 4 · Route") },
			{ TEXT("Strukturierte Einheiten mit Zielwatt – von locker bis Schwelle."),
				TEXT("Structured sessions with target watts – from easy to threshold.") },
			{ TEXT("Rampentest oder 20-Minuten-Test – die FTP wird danach übernommen."), TEXT("Ramp test or 20-minute test – your FTP is taken over afterwards.") },
			{ TEXT("Eine Runde gegen das eingestellte Feld, mit Countdown und Ergebnisliste."), TEXT("One lap against the configured field, with countdown and result list.") },
			{ TEXT("Ein Gruppenleiter, der auf Nachzügler wartet."), TEXT("A group leader who waits for riders dropping back.") },
			{ TEXT("Jede Welt bringt eigene Strecken mit – gesperrte Welten öffnen sich mit deinem Level."), TEXT("Every world brings its own routes – locked worlds open with your level.") },
			{ TEXT("Wähle eine Strecke – mit Enter startet dein Modus auf ihr."), TEXT("Pick a route – Enter starts your mode on it.") },
			{ TEXT("Wähle eine Strecke – das Rennen startet danach."), TEXT("Pick a route – the race starts afterwards.") },
			{ TEXT("Wähle eine Strecke – die Gruppenfahrt startet danach."), TEXT("Pick a route – the group ride starts afterwards.") },
			{ TEXT("Links/rechts: Welt wählen   Esc/M: zurück"), TEXT("Left/right: pick a world   Esc/M: back") },
			{ TEXT("Enter: auf dieser Strecke starten   Esc/M: zurück"), TEXT("Enter: start on this route   Esc/M: back") },
			{ TEXT("Links/rechts: Startpunkt   Enter: auf dieser Strecke starten   Esc/M: zurück"), TEXT("Left/right: start point   Enter: start on this route   Esc/M: back") },
			{ TEXT("Enter: Rennen starten (eine Runde der Welt)   Esc/M: zurück"), TEXT("Enter: start the race (one lap of the world)   Esc/M: back") },
			{ TEXT("Enter: Gruppenfahrt starten   Esc/M: zurück"), TEXT("Enter: start the group ride   Esc/M: back") },
			{ TEXT("Hoch/runter: wählen   Enter: öffnen{0}"), TEXT("Up/down: select   Enter: open{0}") },
			{ TEXT("ohne Sollwerte"), TEXT("without targets") },
			{ TEXT("ohne Sollwerte: du fährst nach Gefühl"), TEXT("without targets: ride by feel") },
			{ TEXT("Blöcke: {0}"), TEXT("Blocks: {0}") },
			{ TEXT("Enter: Welt wählen   Esc/M: zurück"), TEXT("Enter: choose the world   Esc/M: back") },
			{ TEXT("{0}\nEnter: Welt wählen   Esc/M: zurück"), TEXT("{0}\nEnter: choose the world   Esc/M: back") },
			{ TEXT("Strava: lade hoch …"), TEXT("Strava: uploading …") },
			{ TEXT("Problem gespeichert: {0}"), TEXT("Problem saved: {0}") },
			{ TEXT("Problem geladen: {0}"), TEXT("Problem loaded: {0}") },
			{ TEXT("Problem-Datei nicht gelesen – siehe Log"), TEXT("Problem file not read – see log") },
			{ TEXT("Strava: Upload läuft noch"), TEXT("Strava: upload already running") },
			{ TEXT("Strava: nicht angemeldet – Einstellungen → Profil → Strava"), TEXT("Strava: not signed in – Settings → Profile → Strava") },
			// 58.3: the login in the game
			{ TEXT("nicht verbunden"), TEXT("not connected") },
			{ TEXT("verbunden als {0}"), TEXT("connected as {0}") },
			{ TEXT("Strava prüft …"), TEXT("Strava is checking …") },
			{ TEXT("Strava prüft die Anmeldung noch"), TEXT("Strava is still checking the login") },
			{ TEXT("Wattlands: Diese Anfrage gehört zu keiner offenen Anmeldung."), TEXT("Wattlands: this request belongs to no open login.") },
			// also the account page (11.6), which had no translation yet
			{ TEXT("Anmelden"), TEXT("Log in") },
			{ TEXT("Enter"), TEXT("Enter") },
			{ TEXT("E-Mail"), TEXT("E-mail") },
			{ TEXT("Passwort"), TEXT("Password") },
			{ TEXT("Enter: Feld bearbeiten   Esc/M: zurück"), TEXT("Enter: edit field   Esc/M: back") },
			{ TEXT("Client-ID"), TEXT("Client ID") },
			{ TEXT("Client-Secret"), TEXT("Client secret") },
			{ TEXT("Abmelden"), TEXT("Log out") },
			{ TEXT("abgemeldet"), TEXT("logged out") },
			{ TEXT("Browser geöffnet – dort bestätigen"), TEXT("Browser opened – approve there") },
			{ TEXT("Client-ID und Secret eintragen"), TEXT("Enter client ID and secret") },
			{ TEXT("Deine eigene API-Anwendung unter strava.com/settings/api (Callback-Domain „localhost“): Client-ID und Secret eintragen, dann im Browser bestätigen."),
				TEXT("Your own API app at strava.com/settings/api (callback domain \"localhost\"): enter client ID and secret, then approve in the browser.") },
			{ TEXT("Strava: verbunden als {0}"), TEXT("Strava: connected as {0}") },
			{ TEXT("Strava: Schlüsselbund nicht beschreibbar"), TEXT("Strava: keychain not writable") },
			{ TEXT("Strava: Upload läuft schon"), TEXT("Strava: upload already running") },
			{ TEXT("Strava: abgemeldet"), TEXT("Strava: signed out") },
			{ TEXT("Strava: Port 8721 ist belegt"), TEXT("Strava: port 8721 is in use") },
			{ TEXT("Wattlands: Anmeldung erhalten, das Fenster kann geschlossen werden."), TEXT("Wattlands: login received, you can close this window.") },
			{ TEXT("Wattlands: Anmeldung abgebrochen."), TEXT("Wattlands: login cancelled.") },
			{ TEXT("Strava-Anmeldung abgebrochen: {0}"), TEXT("Strava login cancelled: {0}") },
			{ TEXT("Strava-Anmeldung: keine Antwort aus dem Browser"), TEXT("Strava login: no answer from the browser") },
			{ TEXT("Strava: FIT-Datei fehlt"), TEXT("Strava: FIT file missing") },
			{ TEXT("Strava-Anmeldung fehlgeschlagen"), TEXT("Strava sign-in failed") },
			{ TEXT("Strava-Upload fehlgeschlagen"), TEXT("Strava upload failed") },
			// 58.1: Strava's final answer after the status checks
			{ TEXT("Strava: schon hochgeladen (Aktivität {0})"), TEXT("Strava: already uploaded (activity {0})") },
			{ TEXT("Strava: „{0}“ ist online (Aktivität {1})"), TEXT("Strava: \"{0}\" is online (activity {1})") },
			{ TEXT("Strava: „{0}“ war schon bei Strava (Aktivität {1})"), TEXT("Strava: \"{0}\" was on Strava already (activity {1})") },
			{ TEXT("Strava: „{0}“ war schon bei Strava"), TEXT("Strava: \"{0}\" was on Strava already") },
			{ TEXT("Strava hat die Fahrt abgelehnt: {0}"), TEXT("Strava rejected the ride: {0}") },
			{ TEXT("Strava verarbeitet noch – Enter auf der Fahrt fragt später nach"), TEXT("Strava is still processing – Enter on the ride asks again later") },
			{ TEXT("auf Strava"), TEXT("on Strava") },
			{ TEXT("Strava: keine FIT-Datei zu dieser Fahrt"), TEXT("Strava: no FIT file for this ride") },
			{ TEXT("Zubringer"), TEXT("lead-in") },
			{ TEXT("Fahren"), TEXT("Ride") },
			{ TEXT("Welt & Strecke"), TEXT("World & route") },
			{ TEXT("Profil"), TEXT("Profile") },
			{ TEXT("Weiterfahren"), TEXT("Resume") },
			{ TEXT("Fahrt beenden"), TEXT("End ride") },
			{ TEXT("Beenden"), TEXT("Quit") },
			{ TEXT("Weiter"), TEXT("Continue") },
			{ TEXT("Zurück"), TEXT("Back") },
			{ TEXT("zurück zum Hauptmenü"), TEXT("back to main menu") },
			{ TEXT("Einheiten"), TEXT("Units") },
			{ TEXT("Sprache"), TEXT("Language") },
			// 39.1: display tab, the HUD scope and its look
			// 50.2: the HUD page replaces the scope row and lists one row per element
			{ TEXT("Fahrmodus"), TEXT("Mode") },
			{ TEXT("Hauptschalter"), TEXT("Main switch") },
			{ TEXT("Was der Bildschirm beim Fahren zeigt – je Fahrmodus einzeln."), TEXT("What the screen shows while riding – for each ride mode.") }, // 54.10: was missing
			{ TEXT("Anzeigen"), TEXT("Elements") },
			{ TEXT("Zurücksetzen"), TEXT("Reset") },
			{ TEXT("Standard für diesen Modus"), TEXT("standard for this mode") },
			{ TEXT("Computer"), TEXT("Computer") },
			{ TEXT("1-km-Profil"), TEXT("1 km profile") },
			{ TEXT("Rundenprofil"), TEXT("Lap profile") },
			{ TEXT("Karte und Weltname"), TEXT("Map and world") },
			{ TEXT("Fahrerliste"), TEXT("Rider list") },
			{ TEXT("Fahrleiste"), TEXT("Ride bar") },
			{ TEXT("Abzweigung"), TEXT("Turn") },
			{ TEXT("Segment"), TEXT("Segment") },
			{ TEXT("Chat"), TEXT("Chat") },
			{ TEXT("Kamerabewegung"), TEXT("Camera motion") },
			{ TEXT("Anonyme Statistik"), TEXT("Anonymous statistics") },
			{ TEXT("Neue Version {0} verfügbar"), TEXT("New version {0} available") },
			{ TEXT("Download öffnen"), TEXT("Open download") },
			{ TEXT("Version"), TEXT("Version") },
			{ TEXT("Neue Version {0} verfügbar – im Hauptmenü „Download öffnen“"), TEXT("New version {0} available – “Open download” in the main menu") },
			{ TEXT("Meldung"), TEXT("Message") },
			{ TEXT("Links/rechts: ändern   Enter: umschalten   Mausrad/Bild: blättern   Esc/M: zurück"), TEXT("Left/right: change   Enter: toggle   Wheel/Page: scroll   Esc/M: back") },
			{ TEXT("HUD-Stil"), TEXT("HUD style") },
			{ TEXT("Comic"), TEXT("Comic") },
			{ TEXT("Klassik"), TEXT("Classic") },
			{ TEXT("Panorama"), TEXT("Panorama") },
			{ TEXT("Arcade"), TEXT("Arcade") },
			{ TEXT("Ton"), TEXT("Sound") },
			{ TEXT("Tageszeit"), TEXT("Time of day") },
			{ TEXT("Echtzeit"), TEXT("Real time") },
			{ TEXT("Morgen"), TEXT("Morning") },
			{ TEXT("Mittag"), TEXT("Noon") },
			{ TEXT("Abend"), TEXT("Evening") },
			{ TEXT("Nacht"), TEXT("Night") },
			{ TEXT("Nacht (fest)"), TEXT("Night (fixed)") },
			{ TEXT("Musik"), TEXT("Music") },
			{ TEXT("Effekte"), TEXT("Effects") },
			{ TEXT("Umgebung"), TEXT("Ambience") },
			{ TEXT("Wetter"), TEXT("Weather") },
			{ TEXT("Wetter: {0}"), TEXT("Weather: {0}") },
			{ TEXT("Sonne"), TEXT("Sunny") },
			{ TEXT("Bewölkt"), TEXT("Cloudy") },
			{ TEXT("Regen"), TEXT("Rain") },
			{ TEXT("Nebel"), TEXT("Fog") },
			{ TEXT("Sandsturm"), TEXT("Sandstorm") },
			{ TEXT("Jahreszeit"), TEXT("Season") },
			{ TEXT("Automatisch"), TEXT("Automatic") },
			{ TEXT("Sommer"), TEXT("Summer") },
			{ TEXT("Herbst"), TEXT("Autumn") },
			{ TEXT("Winter"), TEXT("Winter") },
			{ TEXT("Lebendigkeit"), TEXT("Liveliness") },
			{ TEXT("Wenig"), TEXT("Little") },
			{ TEXT("Normal"), TEXT("Normal") },
			{ TEXT("Viel"), TEXT("Lots") },
			{ TEXT("Auflösung"), TEXT("Resolution") },
			{ TEXT("Bildrate"), TEXT("Frame rate") },
			{ TEXT("Aus"), TEXT("Off") },
			{ TEXT("An"), TEXT("On") },
			{ TEXT("Unbegrenzt"), TEXT("Unlimited") },
			{ TEXT("Deutsch"), TEXT("Deutsch") },
			{ TEXT("English"), TEXT("English") },
			{ TEXT("ausgerüstet"), TEXT("equipped") },
			{ TEXT("ausrüsten"), TEXT("equip") },
			// 38.12: the rider's own look in the garage
			{ TEXT("Figur"), TEXT("Figure") },
			{ TEXT("Hautton"), TEXT("Skin tone") },
			{ TEXT("Frisur"), TEXT("Hairstyle") },
			{ TEXT("Haarfarbe"), TEXT("Hair colour") },
			{ TEXT("Brille"), TEXT("Glasses") },
			{ TEXT("Fahrer"), TEXT("Male") },
			{ TEXT("Gast"), TEXT("Guest") },
			{ TEXT("Fahrerin"), TEXT("Female") },
			{ TEXT("Kurz"), TEXT("Short") },
			{ TEXT("Zopf"), TEXT("Ponytail") },
			{ TEXT("Schwarz"), TEXT("Black") },
			{ TEXT("Braun"), TEXT("Brown") },
			{ TEXT("Blond"), TEXT("Blond") },
			{ TEXT("Rot"), TEXT("Red") },
			{ TEXT("‹ An ›"), TEXT("‹ On ›") },
			{ TEXT("läuft"), TEXT("running") },
			{ TEXT("Rampentest"), TEXT("Ramp test") },
			{ TEXT("20-min-Test"), TEXT("20-min test") },
			{ TEXT("verbunden"), TEXT("connected") },
			{ TEXT("‹ Automatisch · {0}{1} ›"), TEXT("‹ Automatic · {0}{1} ›") }, // 56.2: what automatic found, 101.1: battery
			// 56.2: the card that explains the marked mode
			{ TEXT("Fahr, wie du willst: keine Vorgabe, keine Uhr. Die Pacer-Gruppen mit 2, 3 und 4 W/kg sind immer unterwegs – häng dich rein oder fahr allein durch die Welt."),
				TEXT("Ride the way you like: no target, no clock. The pacer groups at 2, 3 and 4 W/kg are always out there – hop on or explore the world alone.") },
			{ TEXT("Über hundert strukturierte Einheiten von Erholung bis VO2max. Der Trainer hält im ERG-Modus die Zielwatt, das HUD zeigt Abschnitt, Ziel und Restzeit."),
				TEXT("More than a hundred structured sessions from recovery to VO2max. In ERG mode the trainer holds the target watts, the HUD shows segment, target and time left.") },
			{ TEXT("Rampentest oder 20-Minuten-Test: am Ende steht deine neue FTP, und alle Workouts rechnen ab dann mit ihr."),
				TEXT("Ramp test or 20-minute test: at the end you get your new FTP, and every workout uses it from then on.") },
			{ TEXT("Countdown, Start, eine Runde gegen das eingestellte Feld. Windschatten zählt, am Ziel gibt es die Ergebnisliste."),
				TEXT("Countdown, go, one lap against the field you set up. Drafting counts, the finish brings the results.") },
			{ TEXT("Gemeinsam fahren: der Gruppenleiter hält das Tempo und wartet auf Nachzügler, damit niemand allein bleibt."),
				TEXT("Ride together: the group leader holds the pace and waits for stragglers, so nobody is left alone.") },
			{ TEXT("nicht verbunden: Geräte wählen"), TEXT("not connected: choose devices") },
			// Device selection (2.5)
			{ TEXT("Geräte"), TEXT("Devices") },
			{ TEXT("Trittfrequenz"), TEXT("Cadence") },
			{ TEXT("Puls"), TEXT("Heart rate") },
			{ TEXT("Steuerung"), TEXT("Control") },
			{ TEXT("Status"), TEXT("Status") },
			{ TEXT("‹ Automatisch ›"), TEXT("‹ Automatic ›") },
			{ TEXT("‹ Aus ›"), TEXT("‹ Off ›") },
			{ TEXT(", nicht gefunden"), TEXT(", not found") },
			{ TEXT("über die Leistungsquelle"), TEXT("via the power source") },
			{ TEXT("nicht verfügbar (Powermeter)"), TEXT("not available (power meter)") },
			{ TEXT("{0} · {1} Geräte"), TEXT("{0} · {1} devices") },
			{ TEXT("bereit"), TEXT("ready") },
			// 83.5: ANT+ stick states (WLAnt::StateName)
			{ TEXT("kein USB-Stick"), TEXT("no USB stick") },
			{ TEXT("Stick belegt"), TEXT("stick busy") },
			{ TEXT("Netzwerkschlüssel fehlt"), TEXT("network key missing") },
			{ TEXT("Stick antwortet nicht"), TEXT("stick does not answer") },
			{ TEXT("ANT+: {0}"), TEXT("ANT+: {0}") },
			// Device cards (24.7): state badges
			{ TEXT("automatisch"), TEXT("automatic") },
			{ TEXT("aus"), TEXT("off") },
			// Online riding (11.2)
			{ TEXT("Online fahren"), TEXT("Ride online") },
			{ TEXT("an · {0} in Sicht · {1} ms"), TEXT("on · {0} in sight · {1} ms") },
			{ TEXT("keine Verbindung"), TEXT("no connection") },
			{ TEXT("keine Antwort vom Server"), TEXT("no answer from the server") },
			{ TEXT("Erst unter Profil → Konto anmelden"), TEXT("Log in first under Profile → Account") },
			{ TEXT("nicht angemeldet"), TEXT("not logged in") },
			{ TEXT("an · startet mit der Fahrt"), TEXT("on · starts with the ride") },
			{ TEXT("Konto"), TEXT("Account") },
			{ TEXT("Kein gültiger Server"), TEXT("Not a valid server") },
			{ TEXT("Server ist älter als das Spiel"), TEXT("Server is older than the game") },
			{ TEXT("nicht erreichbar"), TEXT("not reachable") },
			{ TEXT("Weitere Welten"), TEXT("More worlds") },
			{ TEXT("Andere Strecke als auf dem Server: Welt oder Spiel aktualisieren"), TEXT("Road differs from the server's: update world or game") },
			{ TEXT("Spiel ist älter als der Server"), TEXT("Game is older than the server") },
			{ TEXT("Socket ließ sich nicht öffnen"), TEXT("Socket could not be opened") },
			{ TEXT("gefunden"), TEXT("found") },
			{ TEXT("nicht gefunden"), TEXT("not found") },
			{ TEXT("kein Trainer"), TEXT("no trainer") },
			{ TEXT("powermeter"), TEXT("power meter") },
			{ TEXT("Bluetooth nicht verfügbar"), TEXT("Bluetooth unavailable") },
			{ TEXT("Bluetooth nicht erlaubt"), TEXT("Bluetooth not allowed") },
			{ TEXT("Bluetooth aus"), TEXT("Bluetooth off") },
			{ TEXT("unbekannt"), TEXT("unknown") },
			{ TEXT("Links/rechts: wählen   Enter: Liste oder Kalibrieren{0}"),
				TEXT("Left/right: select   Enter: list or calibrate{0}") },
			// Device list (24.8)
			{ TEXT("Gerät wählen"), TEXT("Choose device") },
			{ TEXT("Gerät"), TEXT("device") },
			{ TEXT("Pulssensor"), TEXT("heart rate sensor") },
			{ TEXT("Pulsgurt"), TEXT("heart rate strap") },
			{ TEXT("Hersteller unbekannt"), TEXT("manufacturer unknown") },
			{ TEXT(" · Autoconnect an"), TEXT(" · autoconnect on") },
			{ TEXT(" · Autoconnect aus"), TEXT(" · autoconnect off") },
			{ TEXT(", Autoconnect aus"), TEXT(", autoconnect off") },
			{ TEXT("autoconnect aus"), TEXT("autoconnect off") },
			{ TEXT("Keine Geräte gefunden"), TEXT("No devices found") },
			{ TEXT("Suche läuft …"), TEXT("Searching …") },
			{ TEXT("Unbenanntes Gerät"), TEXT("Unnamed device") },
			// 101.1: battery service and stale pairing
			{ TEXT("Batterie {0} %"), TEXT("Battery {0} %") },
			{ TEXT("Batterie schwach: {0} ({1} %)"), TEXT("Battery low: {0} ({1} %)") },
			{ TEXT(" · Paarung veraltet – Gerät in macOS entfernen"), TEXT(" · stale pairing – remove the device in macOS") },
			{ TEXT("Enter: Gerät wählen   Leertaste: Autoconnect an/aus (gewählt)   D: trennen   Esc/M: zurück"),
				TEXT("Enter: choose device   Space: autoconnect on/off (chosen)   D: disconnect   Esc/M: back") },
			{ TEXT("Geräte in Reichweite. Enter wählt eines aus, die Leertaste schaltet den Autoconnect des gewählten Geräts, D trennt die Verbindung."),
				TEXT("Devices in range. Enter picks one, space switches autoconnect of the chosen device, D disconnects it.") },
			// Spin down/calibration (2.6)
			{ TEXT("Kalibrieren"), TEXT("Calibrate") },
			{ TEXT("Enter: Spindown starten"), TEXT("Enter: start spin down") },
			{ TEXT("läuft: treten, dann ausrollen lassen"), TEXT("running: pedal, then coast") },
			{ TEXT("fertig"), TEXT("done") },
			{ TEXT("fehlgeschlagen oder nicht unterstützt"), TEXT("failed or not supported") },
			{ TEXT("nicht treten"), TEXT("stop pedaling") },
			{ TEXT("nur mit Trainer (Control Point)"), TEXT("trainer only (control point)") },
			{ TEXT("‹ Woche {0}, {1}/{2}: {3} ›"), TEXT("‹ Week {0}, {1}/{2}: {3} ›") },
			{ TEXT(" · {0}/{1} Routen"), TEXT(" · {0}/{1} routes") },
			{ TEXT("eine Route gefahren"), TEXT("one route ridden") },
			{ TEXT("{0} Routen gefahren"), TEXT("{0} routes ridden") },
			{ TEXT("geladen · {0}/{1} Routen"), TEXT("loaded · {0}/{1} routes") },
			{ TEXT("ab Level {0}"), TEXT("from level {0}") },
			{ TEXT("Gesperrt bis Level {0}"), TEXT("Locked until level {0}") },
			{ TEXT("Enter: Welt laden"), TEXT("Enter: load world") },
			{ TEXT("Enter: Strecke wählen"), TEXT("Enter: pick a route") },
			// 130.6: optional world packs download on the world page
			{ TEXT("Enter: laden"), TEXT("Enter: download") },
			{ TEXT("Enter: erneut laden"), TEXT("Enter: try again") },
			{ TEXT("{0}: im Weltmenü laden"), TEXT("{0}: download in the world menu") },
			// 69.5: download worlds on the world page
			{ TEXT("{0} · Enter: laden"), TEXT("{0} · Enter: download") },
			{ TEXT("{0} · Enter: Update laden"), TEXT("{0} · Enter: download update") },
			{ TEXT("{0} · fehlgeschlagen · Enter: erneut laden"), TEXT("{0} · failed · Enter: try again") },
			{ TEXT("Lädt … {0} %"), TEXT("Downloading … {0} %") },
			{ TEXT("Update nötig · Basis {0}"), TEXT("Update needed · base {0}") },
			{ TEXT("installiert · Enter: laden"), TEXT("installed · Enter: load") },
			{ TEXT("nicht eingehängt · Entf: entfernen"), TEXT("not mounted · Del: remove") },
			{ TEXT("Es lädt bereits eine Welt"), TEXT("Another world is downloading") },
			{ TEXT("Links/rechts: Welt wählen   Entf: Welt entfernen   Esc/M: zurück"),
				TEXT("Left/right: choose world   Del: remove world   Esc/M: back") },
			{ TEXT("{0} ist nicht mehr installiert"), TEXT("{0} is no longer installed") },
			{ TEXT("{0} lässt sich nicht entfernen"), TEXT("{0} cannot be removed") },
			{ TEXT("aktiv"), TEXT("active") },
			{ TEXT("{0} ist ab Level {1} frei"), TEXT("{0} unlocks at level {1}") },
			{ TEXT("   {0} ab Level {1}"), TEXT("   {0} at level {1}") },
			{ TEXT("\n{0} freigeschaltet"), TEXT("\n{0} unlocked") },
			{ TEXT("Level {0} erreicht"), TEXT("Level {0} reached") },
			{ TEXT("Dschungel"), TEXT("Jungle") },
			{ TEXT("Großstadt"), TEXT("City") },
			{ TEXT("Alpen"), TEXT("Alps") },
			{ TEXT("Küste"), TEXT("Coast") },
			{ TEXT("Wüste"), TEXT("Desert") },
			{ TEXT("Eis"), TEXT("Ice") },
			{ TEXT("Neon"), TEXT("Neon") },
			{ TEXT("Raumstation"), TEXT("Space Station") },
			{ TEXT("Dörfer"), TEXT("Villages") },
			// Summary
			{ TEXT("Strecke"), TEXT("Distance") },
			// 92.8: the route is not the distance. Same German word had one English entry ("Distance"),
			// which made the wizard step and the race row say "Distance: one lap".
			{ TEXT("Streckenwahl"), TEXT("Route") },
			{ TEXT("Kurs"), TEXT("Route") },
			{ TEXT("Zeit"), TEXT("Time") },
			{ TEXT("Leistung"), TEXT("Power") },
			{ TEXT("Bestleistungen"), TEXT("Best efforts") },
			{ TEXT("Bestzeiten"), TEXT("Best times") },
			{ TEXT("Pulszonen"), TEXT("Heart zones") },
			{ TEXT("Erfahrung"), TEXT("Experience") },
			{ TEXT("Sprint"), TEXT("Sprint") },
			{ TEXT("Berg"), TEXT("Climb") },
			{ TEXT("Runde"), TEXT("Lap") },
			{ TEXT("Runde {0}/{1}"), TEXT("Lap {0}/{1}") },
			{ TEXT("Punkt-zu-Punkt"), TEXT("Point to point") },
			{ TEXT("Erkunden"), TEXT("Explore") },
			{ TEXT("Rennen: eine Runde der Welt"), TEXT("Race: one lap of the world") },
			{ TEXT("Gruppenfahrt: eine Runde der Welt"), TEXT("Group ride: one lap of the world") },
			{ TEXT("Keine Strecke gewählt."), TEXT("No route selected.") },
			{ TEXT("Gewählt: {0} · {1}"), TEXT("Selected: {0} · {1}") },
			{ TEXT(" · Start: {0}"), TEXT(" · Start: {0}") },
			// Messages and HUD
			{ TEXT("Puls {0}{1}"), TEXT("Heart {0}{1}") },
			{ TEXT("{0} Abzeichen"), TEXT("{0} badges") },
			{ TEXT("Level 100 · Maximum"), TEXT("Level 100 · Maximum") },
			{ TEXT("Power-up: {0} (Leertaste)"), TEXT("Power-up: {0} (Space)") },
			{ TEXT("Trainer-Schwierigkeit {0} %"), TEXT("Trainer difficulty {0} %") },
			{ TEXT("Gang {0}/{1}"), TEXT("Gear {0}/{1}") },
			{ TEXT("{0} W/kg   {1} U/min   {2}"), TEXT("{0} W/kg   {1} rpm   {2}") },
			{ TEXT("{0} U/min"), TEXT("{0} rpm") },
			{ TEXT("Tastatur"), TEXT("Keyboard") },
			{ TEXT("Bestzeit: –"), TEXT("Best time: –") },
			{ TEXT("Geradeaus"), TEXT("Straight") },
			{ TEXT("{0}: ←    Abzweigung: →"), TEXT("{0}: ←    Turn: →") },
			{ TEXT("{0}: →    Abzweigung: ←"), TEXT("{0}: →    Turn: ←") },
			{ TEXT("nächste {0}"), TEXT("next {0}") },
			{ TEXT("Links/rechts: Spur"), TEXT("Left/right: lane") },
			{ TEXT("Hoch/runter: Leistung"), TEXT("Up/down: power") },
			{ TEXT("Bild auf/ab: Gang   1–9: Kamera   F1–F9 (Fn): Welt   M: Pause"),
				TEXT("PgUp/PgDn: gear   1–9: camera   F1–F9 (Fn): world   M: pause") },
			{ TEXT("Hoch/runter: ±1 % der FTP"), TEXT("Up/down: ±1 % of FTP") },
			{ TEXT("N: Abschnitt überspringen"), TEXT("N: skip segment") },
			// Ride bar (36.3): chips, camera views, gestures and the hover texts
			{ TEXT("Kamera"), TEXT("Camera") },
			{ TEXT("Foto"), TEXT("Photo") },
			{ TEXT("Gesten"), TEXT("Gestures") },
			{ TEXT("Pause"), TEXT("Pause") },
			// Workout buttons (36.4)
			{ TEXT("Nächster Abschnitt"), TEXT("Next segment") },
			{ TEXT("hinten"), TEXT("behind") },
			{ TEXT("nah"), TEXT("near") },
			{ TEXT("Kopf"), TEXT("head") },
			{ TEXT("Seite"), TEXT("side") },
			{ TEXT("vorn"), TEXT("front") },
			{ TEXT("Vogel"), TEXT("bird") },
			{ TEXT("Drohne"), TEXT("drone") },
			{ TEXT("dynamisch"), TEXT("dynamic") },
			{ TEXT("Daumen hoch"), TEXT("Thumbs up") },
			{ TEXT("Winken"), TEXT("Wave") },
			{ TEXT("Ellbogen"), TEXT("Elbow") },
			{ TEXT("Siegerpose"), TEXT("Victory pose") },
			{ TEXT("Zeigen"), TEXT("Point") },
			{ TEXT("Trinken"), TEXT("Drink") },
			{ TEXT("Arme ausschütteln"), TEXT("Shake the arms") },
			{ TEXT("Kamera: {0} · Tasten 1–9"), TEXT("Camera: {0} · keys 1–9") },
			{ TEXT("Gang {0} · Bild auf/ab"), TEXT("Gear {0} · Page Up/Down") },
			{ TEXT("ERG/SIM umschalten · E"), TEXT("Switch ERG/SIM · E") },
			{ TEXT("Fotomodus · P"), TEXT("Photo mode · P") },
			{ TEXT("Geste wählen · R, G, B, V"), TEXT("Choose a gesture · R, G, B, V") },
			{ TEXT("Tastenübersicht · H"), TEXT("Key list · H") },
			{ TEXT("Pause · M oder Rechtsklick"), TEXT("Pause · M or right click") },
			{ TEXT("Fahrt beendet"), TEXT("Ride finished") },
			{ TEXT("Bestleistung {0}: {1} W"), TEXT("Best {0}: {1} W") },
			{ TEXT("{0} voraus – dranbleiben"), TEXT("{0} ahead – hold the wheel") },
			{ TEXT("{0} aufgesammelt – Leertaste aktiviert"), TEXT("{0} picked up – Space activates") },
			{ TEXT("{0}: {1} – neue Bestzeit"), TEXT("{0}: {1} – new best time") },
			{ TEXT("Ziel erreicht: {0}"), TEXT("Finish: {0}") },
			{ TEXT("Ziel erreicht: {0} – {1}"), TEXT("Finish: {0} – {1}") },
			{ TEXT("Abzeichen: {0} gefahren"), TEXT("Badge: rode {0}") },
			{ TEXT("Abzeichen: {0} – {1}"), TEXT("Badge: {0} – {1}") },
			{ TEXT("{0} aktiv für {1} s"), TEXT("{0} active for {1} s") },
			{ TEXT("{0} beendet: FTP {1} W (vorher {2} W, +{3} XP)"), TEXT("{0} finished: FTP {1} W (was {2} W, +{3} XP)") },
			{ TEXT("{0} beendet: kein gültiges Ergebnis, FTP bleibt bei {1} W"), TEXT("{0} finished: no valid result, FTP stays at {1} W") },
			{ TEXT("{0} beendet: Messlauf, FTP bleibt bei {1} W"), TEXT("{0} finished: test ride, FTP stays at {1} W") },
			{ TEXT("{0}: 20 Minuten, die FTP wird danach übernommen"), TEXT("{0}: 20 minutes, FTP will be updated afterwards") },
			{ TEXT("Workout nicht geladen: {0}\n{1}"), TEXT("Workout not loaded: {0}\n{1}") },
			{ TEXT("Workout beendet: {0} (+{1} XP)"), TEXT("Workout finished: {0} (+{1} XP)") },
			{ TEXT("Gleichmäßig"), TEXT("Steady") },
			{ TEXT("Aufwärmen"), TEXT("Warm-up") },
			{ TEXT("Rampe"), TEXT("Ramp") },
			{ TEXT("Ausfahren"), TEXT("Cool-down") },
			{ TEXT("Intervall"), TEXT("Interval") },
			{ TEXT("Erholung"), TEXT("Recovery") },
			{ TEXT("Freie Fahrt"), TEXT("Free ride") },
			{ TEXT("Pulsziel"), TEXT("Heart rate target") }, // 93.1: the HUD label of a pulse step
			{ TEXT("Watt"), TEXT("Power") }, // 93.1: picker marker for a workout with power targets
			{ TEXT("Danach: {0}  {1} W"), TEXT("Next: {0}  {1} W") },
			{ TEXT("Danach: {0}  Freie Fahrt"), TEXT("Next: {0}  Free ride") },
			{ TEXT("Danach: Ende"), TEXT("Next: End") },
			{ TEXT("Ist {0} W"), TEXT("Now {0} W") },
			{ TEXT("Ist {0} bpm"), TEXT("Now {0} bpm") }, // 88.1
			{ TEXT("Danach: {0}  {1}"), TEXT("Next: {0}  {1}") },
			{ TEXT("Abschnitt {0}/{1}"), TEXT("Segment {0}/{1}") },
			{ TEXT("Gesamt {0}"), TEXT("Total {0}") }, // 54.4: time left in the whole workout
			{ TEXT("{0} · Abschnitt {1}/{2}"), TEXT("{0} · Segment {1}/{2}") }, // 19.3: category in front of the section
			// 113.7: the plates of the arches
			{ TEXT("Start / Ziel"), TEXT("Start / Finish") },
			{ TEXT("Start {0}"), TEXT("Start {0}") },
			{ TEXT("Ziel {0}"), TEXT("Finish {0}") },
			{ TEXT("Feder"), TEXT("Feather") },
			{ TEXT("Aero-Helm"), TEXT("Aero helmet") },
			{ TEXT("Windschatten-Boost"), TEXT("Draft boost") },
			{ TEXT("Unsichtbarkeit"), TEXT("Invisibility") },
			// Menu help
			{ TEXT("{0}Hoch/runter: wählen   Links/rechts: ändern   Enter: auslösen (Grafik: automatisch){1}"),
				TEXT("{0}Up/down: select   Left/right: change   Enter: apply (graphics: automatic){1}") },
			{ TEXT("   M: weiterfahren"), TEXT("   M: resume") },
			{ TEXT("Enter: kaufen oder ausrüsten   Watt-Punkte: {0}   Mausrad/Bild: blättern   Esc/M: zurück"), TEXT("Enter: buy or equip   Watt points: {0}   Wheel/Page: scroll   Esc/M: back") },
			{ TEXT("Enter: zurück zum Hauptmenü"), TEXT("Enter: back to main menu") },
			{ TEXT("   Esc/M: zurück"), TEXT("   Esc/M: back") },
			{ TEXT("Lädt …"), TEXT("Loading …") },
			// 130.3: the content pack gate before the menu
			{ TEXT("Inhalte werden geladen"), TEXT("Loading content") },
			{ TEXT("Inhalte konnten nicht geladen werden"), TEXT("Content could not be loaded") },
			{ TEXT("Enter: erneut versuchen   Esc: beenden"), TEXT("Enter: try again   Esc: quit") },
			{ TEXT("{0} / {1} MB"), TEXT("{0} / {1} MB") },
			{ TEXT("{0} / {1} KB"), TEXT("{0} / {1} KB") },
			// Key list
			{ TEXT("Tasten"), TEXT("Keys") },
			{ TEXT("Links/rechts: Spur und Abzweigung   Hoch/runter: Leistung   Bild auf/ab: Gang   Shift: bremsen"),
				TEXT("Left/right: lane and turn   Up/down: power   PgUp/PgDn: gear   Shift: brake") },
			{ TEXT("1–9: Kamera   F1–F9 (Fn): Welt   Leertaste: Power-up   E: ERG/SIM"),
				TEXT("1–9: camera   F1–F9 (Fn): world   Space: power-up   E: ERG/SIM") },
			{ TEXT("M: Pause   O: Einstellungen (im Menü)   P: Foto"),
				TEXT("M: pause   O: settings (in menu)   P: photo") },
			{ TEXT("Workout: hoch/runter ±1 % der FTP (nur mit Trainer), N überspringt den Abschnitt"),
				TEXT("Workout: up/down ±1 % of FTP (trainer only), N skips the segment") },
			{ TEXT("Foto: Maus blickt, WASD/QE fliegt (Shift schneller), Enter speichert, P/Esc zurück"),
				TEXT("Photo: mouse looks, WASD/QE flies (Shift faster), Enter saves, P/Esc back") },
			{ TEXT("R: Daumen hoch   G: Winken   B: Ellbogen   V: Siegerpose (je 3 s)   T: Trinken   X: Arme ausschütteln   L: Griff   Enter: Chat   U: melden"),
				TEXT("R: thumbs up   G: wave   B: elbow   V: victory (3 s each)   T: drink   X: shake the arms   L: grip   Enter: chat   U: report") },
			{ TEXT("{0} feuert dich an!"), TEXT("{0} cheers you on!") },
			{ TEXT("Chat: höchstens fünf Zeilen je Minute"), TEXT("Chat: five lines a minute at most") },
			{ TEXT("Chat: nicht angenommen"), TEXT("Chat: not taken") },
			{ TEXT("Chat: keine fremde Zeile zum Melden"), TEXT("Chat: no line from another rider to report") },
			{ TEXT("Chat: gemeldet"), TEXT("Chat: reported") },
			{ TEXT("Chat: Meldung nicht angekommen"), TEXT("Chat: report did not arrive") },
			{ TEXT("Gamepad: linker Stick lenkt, Steuerkreuz Leistung, L1/R1 Gang, L2 bremst, X Power-up, Y Kamera, Start Pause"),
				TEXT("Gamepad: left stick steers, D-pad power, L1/R1 gear, L2 brakes, X power-up, Y camera, Start pause") },
			{ TEXT("Maus: Zeile zeigen und anklicken, ‹ › ändert den Wert, rechte Taste zurück"),
				TEXT("Mouse: point at and click a row, ‹ › changes the value, right button back") },
			{ TEXT("Menü: hoch/runter wählen, links/rechts ändern, A/Enter auslösen, B/Esc zurück"),
				TEXT("Menu: up/down select, left/right change, A/Enter apply, B/Esc back") },
			{ TEXT("H: Tastenübersicht ein- und ausblenden"), TEXT("H: show or hide this key list") },
			// 38.6: the grip chip names the hand position on the bar
			{ TEXT("Bremsgriffe"), TEXT("Hoods") },
			{ TEXT("Oberlenker"), TEXT("Tops") },
			{ TEXT("Unterlenker"), TEXT("Drops") },
			{ TEXT("Basislenker"), TEXT("Base bar") },
			{ TEXT("Gerader Griff"), TEXT("Straight bar") },
			{ TEXT("Griff wechseln · L"), TEXT("Change grip · L") },
			// Detail levels
			{ TEXT("Niedrig"), TEXT("Low") },
			{ TEXT("Mittel"), TEXT("Medium") },
			{ TEXT("Hoch"), TEXT("High") },
			{ TEXT("Episch"), TEXT("Epic") },
			{ TEXT("Schwache Grafik: wenig Bewuchs, einfache Schatten, kein Lumen"), TEXT("Low graphics: sparse vegetation, simple shadows, no Lumen") },
			{ TEXT("Laptop: halber Bewuchs, mittlere Schatten"), TEXT("Laptop: half the vegetation, medium shadows") },
			{ TEXT("Lumen-Licht, dichter Bewuchs"), TEXT("Lumen lighting, dense vegetation") },
			{ TEXT("Volle Dichte, weite Sicht, Lumen hoch"), TEXT("Full density, long view distance, high Lumen") },
			{ TEXT("Kino-Qualität: dichtester Bewuchs, höchste Lumen- und Schattenstufe"), TEXT("Cinema quality: densest vegetation, highest Lumen and shadow level") },
			// Found by Scripts/check_translations.py (11.11.2026): these showed in German in the English UI
			{ TEXT("Registrieren"), TEXT("Register") },
			{ TEXT("Renderauflösung"), TEXT("Render resolution") },
			{ TEXT("Rahmen, Laufräder und Trikots: alles, was du zum Fahren brauchst."), TEXT("Frames, wheels and jerseys: everything you need to ride.") },
			{ TEXT("Entfernung, Zeit und Leistung deiner letzten Fahrt."), TEXT("Distance, time and power of your last ride.") },
			{ TEXT("Profil, Garage, Trainer, Anzeige und Grafik an einer Stelle."), TEXT("Profile, garage, trainer, display and graphics in one place.") },
			{ TEXT("Gewicht, FTP und Erfolge: die Zahlen hinter deiner Leistung."), TEXT("Weight, FTP and achievements: the numbers behind your riding.") },
			{ TEXT("Anmelden oder registrieren – mit einem Konto fährst du online mit."), TEXT("Log in or register – with an account you ride online.") },
			{ TEXT("Fahre gegen andere Fahrer und kämpfe um die Platzierung."), TEXT("Race other riders and fight for your place.") },
			{ TEXT("Fahre mit anderen in der Gruppe, im Windschatten."), TEXT("Ride with others in the group, in the draft.") },
			{ TEXT("Ermittle deine Schwelle in einer geführten Testfahrt."), TEXT("Find your threshold in a guided test ride.") },
			{ TEXT("Die Fahrt steht. Zurück ins Menü oder weiterfahren."), TEXT("The ride is paused. Back to the menu or ride on.") },
			{ TEXT("Geräte, Modus, Welt, Strecke – wähle, was du heute fährst."), TEXT("Devices, mode, world, route – choose what you ride today.") },
			{ TEXT("Hoch/runter: wählen   Enter: auslösen   Esc/M: zurück"), TEXT("Up/down: select   Enter: activate   Esc/M: back") },
			{ TEXT("Links/rechts: ändern   Esc/M: zurück"), TEXT("Left/right: change   Esc/M: back") },
		};
		return Map;
	}
}

const TArray<TPair<FKey, TCHAR>>& WLSettings::TypedKeys()
{
	static const TArray<TPair<FKey, TCHAR>> Keys = []()
	{
		TArray<TPair<FKey, TCHAR>> Table;
		for (TCHAR C = 'A'; C <= 'Z'; ++C)
		{
			Table.Emplace(FKey(FName(*FString::Chr(C))), TCHAR(FChar::ToLower(C)));
		}
		static const TCHAR* const Digits[] = { TEXT("Zero"), TEXT("One"), TEXT("Two"), TEXT("Three"), TEXT("Four"),
			TEXT("Five"), TEXT("Six"), TEXT("Seven"), TEXT("Eight"), TEXT("Nine") };
		for (int32 i = 0; i < UE_ARRAY_COUNT(Digits); ++i)
		{
			Table.Emplace(FKey(FName(Digits[i])), TCHAR('0' + i));
		}
		Table.Emplace(EKeys::SpaceBar, TEXT(' '));
		return Table;
	}();
	return Keys;
}

const TArray<const TCHAR*>& WLSettings::HelpLines()
{
	static const TArray<const TCHAR*> Lines = {
		TEXT("Tasten"),
		TEXT(""),
		TEXT("Links/rechts: Spur und Abzweigung   Hoch/runter: Leistung   Bild auf/ab: Gang   Shift: bremsen"),
		TEXT("1–9: Kamera   F1–F9 (Fn): Welt   Leertaste: Power-up   E: ERG/SIM"),
		TEXT("M: Pause   O: Einstellungen (im Menü)   P: Foto"),
		TEXT("Workout: hoch/runter ±1 % der FTP (nur mit Trainer), N überspringt den Abschnitt"),
		TEXT("Foto: Maus blickt, WASD/QE fliegt (Shift schneller), Enter speichert, P/Esc zurück"),
		TEXT("R: Daumen hoch   G: Winken   B: Ellbogen   V: Siegerpose (je 3 s)   T: Trinken   X: Arme ausschütteln   L: Griff   Enter: Chat   U: melden"),
		TEXT(""),
		TEXT("Gamepad: linker Stick lenkt, Steuerkreuz Leistung, L1/R1 Gang, L2 bremst, X Power-up, Y Kamera, Start Pause"),
		TEXT("Maus: Zeile zeigen und anklicken, ‹ › ändert den Wert, rechte Taste zurück"),
		TEXT(""),
		TEXT("Menü: hoch/runter wählen, links/rechts ändern, A/Enter auslösen, B/Esc zurück"),
		TEXT(""),
		TEXT("H: Tastenübersicht ein- und ausblenden"),
	};
	return Lines;
}

const TCHAR* WLSettings::T(const TCHAR* German, int32 Language)
{
	if (Language == 1)
	{
		if (const FString* Found = English().Find(German))
		{
			return **Found;
		}
	}
	return German;
}

const TCHAR* WLSettings::T(const TCHAR* German)
{
	return T(German, UWLProfile::Get().Language);
}

FString WLSettings::Format(const TCHAR* German, const TArray<FString>& Args)
{
	return Format(German, Args, UWLProfile::Get().Language);
}

FString WLSettings::Format(const TCHAR* German, const TArray<FString>& Args, int32 Language)
{
	// FString::Format instead of FString::Printf: the text only comes from the
	// translation table at runtime, Printf requires a literal
	FStringFormatOrderedArguments Ordered;
	for (const FString& Arg : Args)
	{
		Ordered.Emplace(Arg);
	}
	return FString::Format(T(German, Language), Ordered);
}

FString WLSettings::Num(float Value, int32 Decimals)
{
	return FString::Printf(TEXT("%.*f"), Decimals, Value);
}

bool WLSettings::Imperial()
{
	return UWLProfile::Get().Units == 1;
}

bool WLSettings::PrivateServices()
{
	static const bool bOn = FPaths::FileExists(FPaths::ProjectSavedDir() / TEXT("private_services")); // read once, the menu asks every frame
	return bOn;
}

FString WLSettings::DistanceIn(float Km, bool bImperial, int32 Decimals)
{
	// ponytail: decimal point instead of comma, the numbers still come from Printf
	return bImperial
		? FString::Printf(TEXT("%.*f mi"), Decimals, Km * 0.621371f)
		: FString::Printf(TEXT("%.*f km"), Decimals, Km);
}

FString WLSettings::SpeedIn(float Kmh, bool bImperial)
{
	return bImperial ? FString::Printf(TEXT("%.1f mph"), Kmh * 0.621371f) : FString::Printf(TEXT("%.1f km/h"), Kmh);
}

FString WLSettings::ElevationIn(float Meters, bool bImperial)
{
	// "Hm" is the German abbreviation for meters of elevation
	return bImperial ? FString::Printf(TEXT("%.0f ft"), Meters * 3.28084f) : FString::Printf(TEXT("%.0f Hm"), Meters);
}

FString WLSettings::Distance(float Km, int32 Decimals)
{
	return DistanceIn(Km, Imperial(), Decimals);
}

FString WLSettings::Speed(float Kmh)
{
	return SpeedIn(Kmh, Imperial());
}

FString WLSettings::Elevation(float Meters)
{
	return ElevationIn(Meters, Imperial());
}
