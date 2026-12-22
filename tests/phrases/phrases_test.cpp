// The plugin's word checks on German lines: each must read like its English counterpart.
// Run: tests/phrases/run.sh
#include "Gestures.h"
#include "JsonUtil.h"
#include "Phrases.h"
#include "Shown.h"
#include "Promises.h"

namespace MundaneMatters::Game
{
	float HourOfDay() { return 12.0f; }
}
namespace MundaneMatters::TurnPipeline
{
	using Clock = std::chrono::steady_clock;
	std::mutex g_lock;
}

#include "checks.inl"

using namespace MundaneMatters;

const std::unordered_set<std::string>& TurnPipeline::ItemWords()
{
	static const std::unordered_set<std::string> words{ "suesskuchen", "kohlsuppe", "brot", "lachs" };
	return words;
}

namespace
{
	int g_failed = 0, g_checked = 0;

	void Expect(bool ok, const std::string& what)
	{
		++g_checked;
		if (!ok) {
			++g_failed;
			std::cout << "FAIL " << what << "\n";
		}
	}

	using Check = std::function<bool(const std::string&)>;

	void All(const char* name, const Check& check, bool want, std::initializer_list<const char*> lines)
	{
		for (auto* line : lines) {
			Expect(check(line) == want, std::format("{} should be {}: \"{}\" (read as \"{}\")", name, want, line, Phrases::English(line)));
		}
	}

	// Which gates open for a player's line (the services the classifier is asked about, and so its cost).
	std::string Gates(const std::string& playerLine, const std::string& npcLine = "")
	{
		using namespace TurnPipeline;
		const auto p = Phrases::English(playerLine), n = Phrases::English(npcLine);
		std::string out;
		auto add = [&](bool open, const char* name) { out += open ? std::string(out.empty() ? "" : " ") + name : ""; };
		add(MightMove(p, n), "move");
		add(MightMeal(p, n), "meal");
		add(MightRest(p, n), "rest");
		add(MightHold(p, n), "hold");
		add(MightCare(p, n), "care");
		add(MightDrink(p, n), "drink");
		add(MightSit(p, n), "sit");
		add(MightPerform(p, n), "perform");
		add(MightShop(p, n), "shop");
		add(MightRoom(p, n), "room");
		add(MightTrain(p, n), "train");
		add(MightHurtOrMend(p, n), "mend");
		add(MightPromise(p, n) || NamesFood(playerLine), "promise");
		return out;
	}

	void Opens(const char* gate, std::initializer_list<const char*> lines)
	{
		for (auto* line : lines) {
			const auto open = " " + Gates(line) + " ";
			Expect(open.find(" "s + gate + " ") != std::string::npos,
				std::format("\"{}\" should open {}; open: {} (read as \"{}\")", line, gate, open, Phrases::English(line)));
		}
	}

	bool Said(const char* type, const char* item, const char* player, const char* npc, const char* when = "", int confirmed = -1)
	{
		Promises::Promise p;
		p.type = type;
		p.item = item;
		p.timeHint = when;
		p.confirmed = confirmed;
		return Promises::Said(p, player, npc);
	}
}

int main(int argc, char** argv)
{
	if (argc < 3) {
		return 2;
	}
	Expect(Phrases::English("Nein, danke.") == "Nein, danke.", "without a language file a line stays as it is");
	Expect(Phrases::Load(argv[1]) == 1, "the German file loads");

	// ---- English stays as it was ----
	{
		std::ifstream in(argv[2]);
		int n = 0;
		for (std::string line; std::getline(in, line); ++n) {
			Expect(Phrases::English(line) == line, std::format("English changed: \"{}\" -> \"{}\"", line, Phrases::English(line)));
		}
		Expect(n > 3000, "the plugin's English sentences were collected");
	}

	// ---- refusals ----
	using TurnPipeline::PlayerSaidNo;
	All("no", PlayerSaidNo, true, { "No thanks.", "Nein danke.", "Nein, danke.", "Nein.", "Nee, lass mal.", "Lieber nicht.", "Ich möchte lieber nicht.",
		"Ich moechte nicht.", "Ich will das nicht.", "Nicht heute.", "Heute nicht.", "Jetzt nicht.", "Vielleicht ein andermal.", "Kein Interesse.",
		"Vergiss es.", "Schon gut.", "Das ist nicht nötig.", "Mir geht es gut.", "Auf keinen Fall!", "Niemals.", "Nein, das mache ich nicht.", "No, danke." });
	All("no", PlayerSaidNo, false, { "Yes, please.", "Ja, gerne.", "Ja bitte.", "Klar.", "Einverstanden.", "Ich hätte gern ein Zimmer.",
		"Nein, komm, setz dich zu mir.", "Nein, bleib hier.", "Warum nicht.", "Das ist mir recht." });

	// ---- stop, part, stay ----
	using Services::IsStopWords;
	All("stop", IsStopWords, true, { "Wait here.", "Warte hier.", "Warte bitte hier.", "Warte doch mal hier.", "Wartet hier!", "Kannst du hier warten?",
		"Bleib hier.", "Bleibt hier.", "Geh nach Hause.", "Geht nach Hause.", "Du kannst gehen.", "Ihr könnt gehen.", "Folge mir nicht mehr.", "Hör auf, mir zu folgen.",
		"Hört auf, mir zu folgen.", "Hier trennen sich unsere Wege.", "Ich gehe allein weiter.", "Mach, was du willst.", "You can warte hier." });
	All("stop", IsStopWords, false, { "Willst du nach Hause gehen?", "Lass uns nach Hause gehen.", "Gehen wir nach Hause.", "Geh nicht!", "Bleib hier bei mir.",
		"Verlass mich nicht.", "Folge mir.", "Bring mich nach Hause.", "Geh du voran.", "Schönes Wetter heute.", "Ich warte schon lange." });
	using Services::Leaving;
	All("leaving", Leaving, true, { "Auf Wiedersehen.", "Leb wohl!", "Lebt wohl.", "Tschüss!", "Bis bald.", "Bis später.", "Gute Nacht.", "Ich muss jetzt gehen.",
		"Ich muss leider los.", "Ich muss weiter.", "Lass mich in Ruhe!", "Verschwinde!", "Gute Reise." });
	All("leaving", Leaving, false, { "Musst du schon gehen?", "Ich gehe mit dir.", "Ich muss noch nicht gehen.", "Ich gehe nirgendwohin.", "Morgen muss ich weiter.",
		"Schön, dich zu sehen." });
	All("company", Services::PlayerAsksCompany, true, { "Leiste mir Gesellschaft.", "Leistet mir ein wenig Gesellschaft.", "Bleib bei mir.", "Bleib noch ein bisschen.",
		"Bleib noch eine Weile.", "Lass uns Zeit miteinander verbringen.", "Geh nicht!" });
	All("company", Services::PlayerAsksCompany, false, { "Was kostet das?", "Folge mir." });
	All("npc company", Services::NpcOffersCompany, true, { "Ich leiste dir Gesellschaft.", "Ich bleibe bei dir.", "Ich bleibe noch eine Weile." });

	// ---- coming along ----
	auto follow = [](const char* p, const char* n) { return TurnPipeline::MoveProblem("follow", p, n, 1, "").empty(); };
	auto escort = [](const char* p, const char* n, const char* place) { return TurnPipeline::MoveProblem("escort", p, n, 2, place).empty(); };
	Expect(follow("Folge mir.", "Na gut."), "follow: Folge mir");
	Expect(follow("Kommt mit mir!", "Wie Ihr wünscht."), "follow: Kommt mit mir");
	Expect(follow("Hilfst du mir in der Höhle?", "Geh voran, ich folge dir."), "follow: offered");
	Expect(!follow("Schönes Wetter heute.", "In der Tat."), "no follow out of small talk");
	Expect(!follow("Wo ist der Markt?", "Folge mir, hier entlang."), "no follow when they lead");
	Expect(escort("Bring mich nach Weißlauf.", "Gern, komm mit.", "Weißlauf"), "escort: Bring mich nach");
	Expect(!escort("Und jetzt?", "Komm mit nach oben, in mein Zimmer.", ""), "upstairs is no escort");
	All("npc agrees to move", TurnPipeline::NpcAgreesToMove, true, { "Folgt mir.", "Hier entlang.", "Ich zeige Euch den Weg.", "Ich bringe dich hin.", "Geh voran.",
		"Gehen wir.", "Auf geht's!", "Ich folge dir.", "Nach dir." });
	All("npc agrees to visit", TurnPipeline::NpcAgreesToVisit, true, { "Klar, komm rein.", "Natürlich.", "Warum nicht.", "Gerne." });
	All("npc agrees to visit", TurnPipeline::NpcAgreesToVisit, false, { "Nicht jetzt.", "Ein andermal.", "Das ist zu weit.", "Ich kenne dich kaum.", "Lieber nicht." });
	All("visit", Services::VisitWords, true, { "Gehen wir zu dir?", "Lass uns zu mir gehen.", "Gehen wir nach Hause.", "Kommst du mit zu mir nach Hause?" });
	All("visit", Services::VisitWords, false, { "Schönes Wetter.", "Was kostet das Brot?" });
	All("meet", Services::MeetWords, true, { "Treffen wir uns morgen?", "Wo treffen wir uns?", "Wir sehen uns dort." });
	All("meet", Services::MeetWords, false, { "Morgen regnet es.", "Bis morgen." });

	// ---- living together, beds ----
	All("move in", MoveIn::PlayerAsks, true, { "Zieh bei mir ein.", "Zieh doch bei mir ein.", "Willst du bei mir einziehen?", "Möchtet Ihr bei mir wohnen?", "Wohn bei mir." });
	All("move in", MoveIn::PlayerAsks, false, { "Kann ich bei dir schlafen?", "Wo wohnst du?", "Komm mit zu mir." });
	All("move out", MoveIn::MoveOutWords, true, { "Du musst ausziehen.", "Du kannst hier nicht mehr wohnen.", "Verlass mein Haus!" });
	All("move out", MoveIn::MoveOutWords, false, { "Zieh deine Rüstung aus.", "Gehen wir aus dem Haus.", "Ich ziehe weiter." });
	All("bed", MoveIn::BedWords, true, { "Das ist dein Bett.", "Dieses Bett gehört dir.", "Such dir ein Bett aus.", "Du kannst hier schlafen." });
	All("bed", MoveIn::BedWords, false, { "Welches Bett ist deins?", "Ist das dein Bett?", "Schläfst du hier?" });
	All("bedroll here", Ledger::BedrollHereWords, true, { "Ich lege die Bettrolle hierher.", "Ich schiebe den Schlafsack ans Feuer." });
	All("bedroll here", Ledger::BedrollHereWords, false, { "Wo ist mein Schlafsack?" });
	All("bedroll up", Ledger::BedrollPickUpWords, true, { "Ich hebe meinen Schlafsack auf.", "Ich packe die Bettrolle ein.", "Ich räume den Schlafsack weg.",
		"Ich rolle meine Bettrolle zusammen." });
	All("bedroll up", Ledger::BedrollPickUpWords, false, { "Ich lege die Bettrolle hierher.", "Schöner Schlafsack." });

	// ---- the player's promises ----
	auto firm = [](const std::string& s) { return Pledges::Commits(s) && !Pledges::Unsure(s); };
	All("firm promise", firm, true, { "I'll bring you mead tomorrow.", "Ich bringe dir morgen Met.", "Ich bring dir morgen Met, versprochen.", "Ich verspreche es.",
		"Ich verspreche dir, dass ich komme.", "Du hast mein Wort.", "Morgen bringe ich dir Brot.", "Ich komme morgen wieder.", "Ich werde dir helfen.",
		"Verlass dich auf mich.", "Mach ich.", "Klar, mache ich.", "Ich zahle dir fünfzig Gold." });
	All("firm promise", firm, false, { "Vielleicht bringe ich dir Met.", "Ich bringe dir vielleicht morgen Met.", "Ich versuche es.", "Ich werde es versuchen.", "Mal sehen.",
		"Ich kann nichts versprechen.", "Ich komme, wenn ich kann.", "Was meinst du?", "Irgendwann vielleicht.", "Brauchst du etwas?", "Schönes Wetter heute.",
		"Ich könnte dir Met bringen.", "Ich tue mein Bestes." });
	All("oath", Pledges::Oath, true, { "Ich verspreche es.", "Ehrenwort.", "Ich schwöre es.", "Ihr habt mein Wort.", "Ich mache es wieder gut." });
	All("oath", Pledges::Oath, false, { "Ich gehe morgen dorthin.", "Klar." });
	All("visit promise", Pledges::SaysVisit, true, { "Ich komme morgen wieder.", "Ich komme bald vorbei.", "Ich werde dich besuchen.", "Ich schaue morgen vorbei." });
	All("visit promise", Pledges::SaysVisit, false, { "Leb wohl.", "Bis später.", "Ich muss los." });
	All("strong", Pledges::StrongCommit, false, { "Klar.", "Ja.", "In Ordnung, leb wohl." });
	All("joint plan", Pledges::JointPlan, true, { "Lass uns jagen gehen.", "Wir gehen zusammen." });
	All("withdraws", Pledges::Withdraws, true, { "Das ist kein Versprechen.", "Ich kann es nicht versprechen.", "Keine Garantie." });
	All("withdraws", Pledges::Withdraws, false, { "Ich verspreche es.", "Versprochen!" });
	All("farewell", Pledges::IsFarewell, true, { "Leb wohl.", "Auf Wiedersehen!", "Danke. Ich muss los.", "Pass auf dich auf." });
	All("farewell", Pledges::IsFarewell, false, { "Musst du gehen?", "Was kostet das?" });
	All("rough", Pledges::IsRough, true, { "Halt die Klappe!", "Du Idiot!", "Ich bringe dich um!", "Das wirst du bereuen." });
	All("rough", Pledges::IsRough, false, { "Ich bringe dir Met.", "Danke dir.", "Die Suppe ist gut." });
	All("asks promises", [](const std::string& s) { return Pledges::AsksAboutPromises(s, true); }, true, { "Was habe ich versprochen?", "Was habe ich dir versprochen?" });
	All("asks promises", [](const std::string& s) { return Pledges::AsksAboutPromises(s, true); }, false, { "Ich verspreche es.", "Versprochen." });
	Expect(Pledges::StatesAmount("Ich zahle dir fünfzig Gold.", 50) && Pledges::StatesAmount("Ich zahle dir zweihundert Septime.", 200), "amounts in words");
	Expect(!Pledges::StatesAmount("Ich zahle dir morgen.", 50), "no amount said");
	All("repays", Pledges::RepaysDebt, true, { "Ich zahle es dir zurück.", "Ich zahle dir morgen alles zurück." });

	// ---- what the NPC promises, really said ----
	Expect(Said("give_item", "Kohlsuppe", "Ich habe Hunger.", "Hier, nimm eine Schüssel Kohlsuppe."), "item: Kohlsuppe");
	Expect(Said("give_item", "Süßkuchen", "Hast du etwas zu essen?", "Ich habe noch zwei Süßkuchen für dich."), "item: Süßkuchen");
	Expect(Said("give_item", "Apfel", "Kann ich ein paar Äpfel haben?", "Bedien dich."), "item: Apfel / Äpfel");
	Expect(Said("give_item", "bread", "Hast du Brot?", "Ja, hier."), "item in English, said in German");
	Expect(!Said("give_item", "Schwert", "Schönes Wetter.", "In der Tat."), "an item nobody named");
	Expect(Said("give_gold", "", "Und mein Lohn?", "Hier sind deine Münzen."), "coin");
	Expect(!Said("give_gold", "", "Danke.", "Gern geschehen."), "no coin named");
	Expect(Said("give_key", "", "Ich möchte dich öfter sehen.", "Dann nimm meinen Ersatzschlüssel."), "key");
	Expect(Said("offer_bed", "", "Kann ich heute Nacht bei dir schlafen?", "Natürlich."), "bed: asked and agreed");
	Expect(Said("offer_bed", "", "Ich bin müde.", "Du kannst heute Nacht hier schlafen."), "bed: offered");
	Expect(Said("offer_bed", "", "Danke für alles.", "Du bist hier immer willkommen."), "bed: always welcome");
	Expect(!Said("offer_bed", "", "Schönes Haus.", "Danke dir."), "no bed out of small talk");
	Expect(!Said("offer_bed", "", "Kann ich bei dir schlafen?", "Nein, das geht nicht."), "bed: refused");
	Expect(Said("meet", "Weißlauf", "Treffen wir uns morgen?", "Morgen bei Sonnenaufgang. Sei pünktlich.", "morgen", 1), "meeting: firm");
	Expect(!Said("meet", "Weißlauf", "Treffen wir uns morgen?", "Vielleicht. Mal sehen.", "morgen", -1), "meeting: only a maybe");
	Expect(!Said("meet", "Weißlauf", "Wo finde ich dich?", "Ich bin meistens in der Taverne.", "", -1), "meeting: only where they usually are");
	All("gift", Promises::UnnamedGiftWords, true, { "Ich habe etwas für dich.", "Ich hab was für dich.", "Das ist für dich.", "Ich habe dir etwas mitgebracht.",
		"Hier ist ein Geschenk für dich." });
	All("gift", Promises::UnnamedGiftWords, false, { "Dieser Met ist für dich.", "Was hast du für mich?", "Ich habe eine Frage." });

	// ---- names of things ----
	auto score = [](const char* said, const char* name) { return Promises::Score(Promises::Tokens(said, true), name); };
	Expect(score("Äpfel", "Roter Apfel") > 0 && score("die Suppe", "Gemüsesuppe") > 0 && score("Met", "Nordmet") > 0, "German names, other forms");
	Expect(score("mead", "Nordmet") > 0 && score("venison stew", "Wildeintopf") > 0, "English word, German name");
	Expect(score("Eisenschwert", "Eisenbarren") == 0 && score("Brot", "Kohlsuppe") == 0 && score("iron sword", "Iron Ingot") == 0, "another thing");
	Expect(score("sweet rolls", "Sweet Roll") == 10.0 && score("S\xFC\xDFkuchen", "Süßkuchen") > 0, "English as before; Windows-1252 names");

	// ---- prices, times, threats, gestures ----
	All("price", Trade::AsksPrice, true, { "Wie viel kostet das?", "Was kostet ein Apfel?", "Wie teuer ist das Schwert?", "Ich möchte ein Schwert kaufen.",
		"Was gibst du mir für diese Felle?" });
	All("price", Trade::AsksPrice, false, { "Guten Morgen.", "Schönes Wetter heute." });
	auto due = [](const char* hint) { return Ledger::DueFromHint(hint).value_or(-1.0f); };
	for (auto [de, en] : std::initializer_list<std::pair<const char*, const char*>>{ { "morgen", "tomorrow" }, { "morgen früh", "tomorrow morning" }, { "heute Abend", "tonight" },
			 { "bei Sonnenaufgang", "at sunrise" }, { "in zwei Stunden", "in two hours" }, { "in drei Tagen", "in three days" }, { "nächste Woche", "next week" },
			 { "morgen Mittag", "tomorrow at noon" }, { "um Mitternacht", "midnight" }, { "übermorgen", "in two days" }, { "am Nachmittag", "in the afternoon" } }) {
		Expect(due(de) == due(en) && due(en) > 0, std::format("time: {} = {} ({} / {})", de, en, due(de), due(en)));
	}
	Expect(due("nach dem Auftrag") == -1.0f, "no clear time");
	All("threat", VanillaLines::Threatens, true, { "Rede, oder ich bringe dich um!", "Das wirst du bereuen!", "Wag es nicht!", "Raus damit, sonst setzt es was!" });
	All("threat", VanillaLines::Threatens, false, { "Ich bringe dir Met.", "Kommst du oder nicht?", "Hilf mir bitte." });
	auto act = [](const char* line) {
		std::string out;
		for (auto& a : Gestures::Read(line, "Jördis")) {
			out += a.kind == Gestures::Act::Kind::kIdle ? a.idle : std::to_string(static_cast<int>(a.kind));
		}
		return out;
	};
	Expect(act("*Sie lacht.* Schön!") == "IdleLaugh" && act("*Jördis schüttelt den Kopf.*") == "IdleHeadShake", "gestures");
	Expect(act("*zieht ihr Schwert*") == "1" && act("*Svana lacht.*").empty() && act("Er lacht gern.").empty(), "gestures: weapon, someone else, not narrated");

	// ---- the gates: what is worth asking the classifier ----
	Opens("room", { "Ich brauche ein Zimmer.", "Ich moechte ein Zimmer.", "Ich möchte ein Zimmer.", "Habt Ihr ein Bett für die Nacht?" });
	Opens("shop", { "Zeig mir deine Waren.", "Zeigt mir Eure Waren.", "Was hast du zu verkaufen?", "Ich nehme drei Äpfel.", "Was kostet das?" });
	Opens("train", { "Kannst du mir Bogenschießen beibringen?", "Bring mir das Kämpfen bei.", "Ich möchte trainieren." });
	Opens("care", { "Ich bin verletzt.", "Kannst du mein Schwert schärfen?", "Ich bin krank.", "Kannst du das kochen?" });
	Opens("meal", { "Lass uns zusammen essen.", "Hast du Hunger?", "Kommst du zum Abendessen?" });
	Opens("drink", { "Trinken wir etwas?", "Eine Runde Met!", "Lust auf ein Bier?" });
	Opens("sit", { "Setz dich zu mir.", "Setzen wir uns ans Feuer.", "Leiste mir Gesellschaft." });
	Opens("rest", { "Lass uns schlafen gehen.", "Ich bin müde.", "Schlagen wir hier das Lager auf." });
	Opens("hold", { "Kannst du mein Schwert für mich aufbewahren?", "Pass auf meine Sachen auf.", "Gib mir mein Schwert zurück." });
	Opens("perform", { "Sing uns ein Lied.", "Spiel etwas auf deiner Laute.", "Kannst du Ragnar der Rote spielen?" });
	Opens("move", { "Folge mir.", "Bring mich nach Weißlauf.", "Wo ist die Taverne?", "Wie komme ich nach Rifton?", "Wo wohnst du?" });
	Opens("mend", { "Es tut mir leid.", "Verzeih mir.", "Du Idiot!", "Entschuldigung." });
	Opens("promise", { "Kann ich etwas Suppe haben?", "Ich bringe dir morgen Brot.", "Hast du Süßkuchen?", "Kann ich mir deine Spitzhacke leihen?" });
	for (auto* line : { "Schönes Wetter heute.", "Schönes Wetter, oder?", "Wie geht es dir?", "Guten Tag!", "Die Drachen sind zurückgekehrt.", "Ich habe viel über Himmelsrand gehört.",
			 "Der Krieg ist schrecklich.", "Das ist wirklich schön hier.", "Bist du müßig?" }) {
		Expect(Gates(line).empty(), std::format("small talk costs nothing: \"{}\" opens {} (read as \"{}\")", line, Gates(line), Phrases::English(line)));
	}
	Expect(!Gates("Где здесь таверна?").empty(), "a language without a file is still left to the classifier");

	// ---- found in review ----
	// Everyday English with words that German also has.
	for (auto* line : { "You have a problem? I will take care of it.", "If there is a problem I will come back tomorrow.", "I drink, I will pay.",
			 "A drink? I will not.", "Pass, I will not go.", "Let me pass or die.", "What was the problem, Holt?", "Is there a hole in the wall?",
			 "Do not alter it, am I clear?", "The red one was mine.", "If he falls he will die.", "A blank page was all I found.", "The drum was loud, man.",
			 "Herein lies a man who was brave.", "Nah, I will pass.", "Will the mist lift?", "Thou hast a gilt ring, was it a gift?", "The herd was fast.",
			 "He dies at dawn, so will I.", "Was that a mistake or a problem?", "An elf was here, also a man.", "The cave is dank, it was a bad idea.",
			 "Two hundred gold, or I will walk.", "I am an elf, not a man.", "My art will not die.", "Tell her I was in the hall.", "It will be warm in bed.",
			 "The winter was hard, the land bare.", "I was hungry, so I ate.", "The boot was old, the hut also.", "Die, you bastard!", "No rest for the wicked.",
			 "I made a wage as a guard, so what?", "What a day it was.", "Has the war come to this?", "Her hand was on the hilt.", "The first man in will die." }) {
		Expect(Phrases::English(line) == line, std::format("English stays: \"{}\" -> \"{}\"", line, Phrases::English(line)));
	}
	// A "nicht" anywhere in it takes the promise back; asking isn't promising.
	for (auto* line : { "Ich komme morgen nicht wieder.", "Ich gebe dir kein Gold.", "Ich bringe dir morgen keinen Met.", "Ich helfe dir nicht.", "Mach ich nicht.",
			 "Ich verspreche es nicht.", "Nein, ich bringe ihn dir nicht.", "Ich zahle dir nichts.", "Ich werde dir das Gold nicht geben.", "Natürlich nicht.",
			 "Bringe ich dir morgen Met?", "Ich bringe es dir nie.", "Das mache ich nicht.",
			 "Ich helfe dir jetzt nicht.", "Ich bringe dir den Met heute nicht.", "Ich komme lieber nicht.", "Das mache ich lieber nicht.", "Ich bringe dir auf keinen Fall Met.",
			 "Ich gebe dir unter keinen Umständen Gold.", "Auf keinen Fall gebe ich dir Gold.", "Ich folge dir jetzt nicht.", "Ich komme heute Abend nicht.", "Natürlich komme ich nicht.",
			 "Ich bringe dir niemals Met.", "Ich bringe dir bis morgen keinen Met.", "Ich komme bis morgen nicht zurück.", "Das mache ich bis morgen nicht.", "Das schaffe ich bis morgen nicht.",
			 "Bis morgen schaffe ich das nicht.", "Ich helfe dir nicht, sondern gehe nach Hause.", "Ich helfe dir denn nicht.", "Ich will dir nicht helfen.", "Ich kann dir den Met nicht bringen." }) {
		Expect(!Pledges::Commits(line) && !Pledges::StrongCommit(line) && !Pledges::Oath(line), std::format("no promise: \"{}\" ({})", line, Phrases::English(line)));
	}
	for (auto* line : { "Ich bringe dir morgen Met, keine Sorge.", "Ich bringe dir morgen Met und vergesse es nicht.", "Ich komme morgen wieder, nicht wahr?",
			 "Ich verspreche, dass ich dich nicht verlasse.", "Nein, ich vergesse es nicht. Ich bringe dir den Met morgen.", "Ich helfe dir wenn du nicht lügst.", "Mach dir keine Sorgen ich bringe dir Met.",
			 "Ich bringe dir morgen Met und was gibst du mir dafür?", "Ich zahle dir nicht fünfzig sondern hundert Gold.", "Ich bringe dir nicht nur Met.", "Ich komme nicht zu spät.", "Warum nicht? Ich mache das." }) {
		Expect(Pledges::Commits(line), std::format("still a promise: \"{}\" ({})", line, Phrases::English(line)));
	}
	Expect(Pledges::Unsure("Falls ich es schaffe, bringe ich dir Met."), "a promise with an if");
	Expect(!Phrases::English("Nein, ich folge dir nicht.").contains("i'll follow"), "they won't follow");
	All("threat", VanillaLines::Threatens, false, { "Sonst noch etwas?", "Sonst nichts?", "Wer sonst?", "Was brauchst du sonst?", "Ich nehme das Brot, sonst nichts.",
		"Komm schnell, sonst wird die Suppe kalt.", "Ich schneide dir ein Stück Brot ab.", "Ich bringe dich um die Ecke zum Markt." });
	All("threat", VanillaLines::Threatens, true, { "Gib mir das Gold, sonst setzt es was!", "Ich bringe dich um!", "Her damit, sonst bringe ich dich um!" });
	All("rough", Pledges::IsRough, false, { "Sonst noch etwas?", "Wer sonst?", "Ich nehme das Brot, sonst nichts." });
	for (auto* line : { "Natürlich habe ich nichts dagegen.", "Natürlich vergesse ich dich nicht.", "Klar macht mir das nichts aus." }) {
		Expect(!TurnPipeline::PlayerSaidNo(line), std::format("not a refusal: \"{}\" ({})", line, Phrases::English(line)));
	}
	Expect(TurnPipeline::PlayerSaidNo("Natürlich nicht."), "of course not");
	Expect(!Pledges::Withdraws("Ich verspreche dir nie zu lügen.") && !Pledges::Withdraws("Ich verspreche nichts zu sagen."), "a vow not to is no taking back");
	Expect(Phrases::English("Das ist nicht wahr.") == "that is not true.", "not true");
	for (auto* line : { "Gib acht auf dich.", "Der alte Elf ist müde.", "Elf, gib mir Gold." }) {
		Expect(Phrases::English(line).find_first_of("0123456789") == std::string::npos, std::format("no amount: {}", line));
	}
	{
		std::string many;
		for (int i = 0; i < 11; ++i) {
			many += "hundert ";
		}
		Expect(JsonUtil::ParseNumber(many).value_or(-1) > 0, "a senseless amount stays an amount");
	}
	All("goodbye", Pledges::IsFarewell, true, { "Bis morgen!", "Tschüss, bis morgen.", "Gut, bis später!", "Bis bald." });
	Expect(Phrases::English("Ich bringe dir den Met bis morgen.").contains("by tomorrow") && Pledges::Commits("Ich bringe dir den Met bis morgen."), "by tomorrow");
	Expect(Pledges::StatesAmount("Ich zahle dir elf Goldstücke.", 11), "eleven gold pieces");
	// One thing isn't another because it ends alike.
	Expect(score("sweet roll", "Troll Fat") == 0 && score("Sweet Roll", "Blank Scroll") == 0 && score("Met", "Iron Helmet") == 0 && score("Wert", "Eisenschwert") == 0 &&
			   score("Wein", "Schwein") == 0 && score("Schwert", "Eisenschwert") > 0 && score("Suppe", "Kohlsuppe") > 0, "names that only end alike");
	Expect(!Said("give_item", "Wein", "Was ist das für ein Haus?", "Ein altes Haus.", "", -1) && !Said("give_item", "Schwert", "Was ist das wert?", "Nicht viel.", "", -1), "never named");
	// Amounts.
	for (auto& [said, value] : std::initializer_list<std::pair<const char*, double>>{ { "einundzwanzig", 21 }, { "fünfunddreißig", 35 }, { "neunundneunzig", 99 }, { "hunderteins", 101 },
			 { "hundertzwanzig", 120 }, { "dreihundertfünfzig", 350 }, { "tausendfünfhundert", 1500 }, { "fünftausend", 5000 }, { "zehntausend", 10000 }, { "ein hundert Gold", 100 },
			 { "zwei hundert", 200 }, { "ein tausend Gold", 1000 }, { "ein paar hundert", 300 }, { "zwei Dutzend Pfeile", 24 }, { "ein Dutzend Äpfel", 12 }, { "1.500 Septime", 1500 },
			 { "zweitausenddreihundertvierundfünfzig", 2354 }, { "hundert und zehn", 110 }, { "2 hundert", 200 }, { "anderthalb", 1.5 }, { "zweieinhalb", 2.5 }, { "drei Äpfel", 3 },
			 { "ein Apfel", 1 }, { "ein halbes Dutzend", 6 }, { "Ich zahle dir acht Gold.", 8 }, { "Ich gebe dir elf Gold.", 11 } }) {
		const auto got = JsonUtil::ParseNumber(said);
		Expect(got && std::abs(*got - value) < 0.01, std::format("amount: {} is {} ({})", said, got.value_or(-1), Phrases::English(said)));
	}
	Expect(Pledges::StatesAmount("Ich zahle dir fünfunddreißig Gold.", 35) && Pledges::StatesAmount("Ich zahle dir 1.500 Gold.", 1500) && !Pledges::StatesAmount("Ich zahle dir zwei hundert Gold.", 300), "amounts said");
	Expect(due("in achtundvierzig Stunden") == due("in 48 hours"), "in 48 hours");
	All("stop", Services::IsStopWords, true, { "Du brauchst mir nicht mehr zu folgen.", "Ich brauche dich nicht mehr.", "Wir trennen uns hier.", "Ab hier gehe ich allein.",
		"Warten Sie bitte hier.", "Bleiben Sie hier.", "Gehen Sie nach Hause." });
	Expect(!Pledges::IsFarewell("Verschwinde nicht.") && !Services::Leaving("Verschwinde nicht."), "not a goodbye");
	Expect(Trade::AsksPrice("Was gibst du mir für diese Felle?"), "what they'd pay");
	// ---- what the player sees ----
	Shown::Use("GERMAN");  // as the game's own setting spells it
	for (auto& [english, german] : std::initializer_list<std::pair<const char*, const char*>>{
			 { "Rent a room", "Zimmer mieten" },
			 { "Hulda gave you Iron Sword (2).", "Hulda hat Euch gegeben: Iron Sword (2)." },
			 { "Hulda (Friend): still upset", "Hulda (Freund(in)): noch immer verärgert" },
			 { "Returned Iron Pickaxe to Gestur Rockbreaker", "Zurückgegeben an Gestur Rockbreaker: Iron Pickaxe" },
			 { "Promise to Hulda: bring Mead (by tomorrow)", "Versprechen an Hulda: mitbringen: Mead (bis morgen)" },
			 { "Lydia will meet you: The Bannered Mare, tomorrow morning", "Lydia trifft Euch: The Bannered Mare, morgen früh" },
			 { "Buy: not done, the popup needs Magelight.", "Kaufen: nicht ausgeführt, das Fenster braucht Magelight." },
			 { "Adrianne improved your Steel Sword (Fine)", "Adrianne hat Euer Stück verbessert: Steel Sword (Edel)" },
			 { "Returned Key to Breezehome to Lydia", "Zurückgegeben an Lydia: Key to Breezehome" },
			 { "You gave Key to Breezehome to Lydia.", "Ihr habt Lydia gegeben: Key to Breezehome." },
			 { "Promise to Lydia: bring Amulet (old) (by tomorrow)", "Versprechen an Lydia: mitbringen: Amulet (old) (bis morgen)" },
			 { "Lydia will meet you: Dragonsreach, Whiterun, tomorrow", "Lydia trifft Euch: Dragonsreach, Whiterun, morgen" },
			 { "Sit on the grass for 2 hours", "2 Stunden sitzen (im Gras)" },
			 { "Bed on this floor", "Bett auf dieser Etage" },
			 { "Something nobody translated", "Something nobody translated" }, { "Lydia", "Lydia" }, { "", "" } }) {
		Expect(Shown::Text(english) == german, std::format("shown: \"{}\" is \"{}\"", english, Shown::Text(english)));
		Expect(Shown::Text(Shown::Text(english)) == german, "shown: twice is the same");
	}
	for (auto* other : { "ENGLISH", "English", "FRENCH", "" }) {
		Shown::Use(other);
		Expect(Shown::Text("Rent a room") == "Rent a room", "shown: English without a file for the language");
	}

	std::cout << g_checked << " checks, " << (g_failed ? std::format("{} FAILED\n", g_failed) : "ALL OK\n"s);
	return g_failed ? 1 : 0;
}
