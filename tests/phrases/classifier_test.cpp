// What the plugin does with a classifier's answer, with a stub in place of the model and the game: the
// answers here are often wrong on purpose. A player's no that the plugin knows, a service nobody offers and a hedged promise
// must hold whatever it says. Whether the NPC said no is the classifier's to judge: nothing checks that.
// No model is called.
// Run: tests/phrases/run.sh
#include "Gestures.h"
#include "JsonUtil.h"
#include "Phrases.h"
#include "Pledges.h"
#include "Promises.h"

namespace
{
	std::vector<std::string> g_did;  // what the exchange set off, in order

	void Did(std::string what) { g_did.push_back(std::move(what)); }
}

// ---- the game and SkyrimNet, as far as the handler looks ----
namespace RE
{
	enum class ITEM_REMOVE_REASON { kStoreInTeammate };
	class TESForm
	{
	public:
		template <class T>
		static T* LookupByID(FormID) { static T form; return &form; }
	};
	class TESBoundObject
	{
	public:
		const char* GetName() const { return "item"; }
	};
	class Actor
	{
	public:
		const char* GetName() const { return "Player"; }
		void RemoveItem(TESBoundObject*, int, ITEM_REMOVE_REASON, void*, Actor*) {}
	};
	class PlayerCharacter : public Actor
	{};
}
namespace SKSE
{
	struct Tasks
	{
		template <class F>
		void AddTask(F f) { f(); }
	};
	Tasks* GetTaskInterface() { static Tasks t; return &t; }
}
namespace logger
{
	template <class... A>
	void warn(std::format_string<A...>, A&&...) {}
}
namespace MundaneMatters
{
	namespace Game
	{
		float HourOfDay() { return 12.0f; }
		float Hours() { return 100.0f; }
		void Notify(const std::string&) {}
		void DebugNotify(const std::string&) {}
		std::string NameOf(RE::Actor*) { return "Hulda"; }
		RE::PlayerCharacter* Player() { static RE::PlayerCharacter p; return &p; }
		std::int32_t ItemCount(RE::Actor*, RE::TESBoundObject*) { return 0; }
	}
	namespace SkyrimNet
	{
		bool ConfigBool(const char*, bool fallback) { return fallback; }
		float ConfigFloat(const char*, float fallback) { return fallback; }
		int AddMemory(RE::FormID, const std::string&, float) { return 0; }
	}
	namespace Services
	{
		struct Args
		{
			std::int32_t price = 0;
			bool free = false;
			std::string place;
			bool ownTrip = false;
			std::string item;
			std::int32_t qty = 1;
			bool each = false;
			float hours = 0.0f;
			std::string how;
		};
		bool IsCare(const std::string& id) { return id == "heal" || id == "cook" || id == "mend" || id == "cure"; }
		std::string VisitLine(RE::FormID) { return {}; }
	}
	namespace VanillaLines
	{
		bool FiredRecently(RE::FormID, int) { return false; }
	}
	namespace Trust
	{
		void OnExchange(RE::FormID, const std::string&, bool accepted)
		{
			if (accepted) {
				Did("forgive");
			}
		}
	}
	namespace Ledger
	{
		void AgreeSleeping(RE::FormID, const std::string&) {}
		bool HasBedLoan(RE::FormID) { return false; }
		bool IsGuest(RE::FormID) { return false; }
		bool IsPending(RE::FormID, const Promises::Promise&) { return false; }
		void Cancel(RE::FormID, const Promises::Promise& p) { Did("cancel " + Promises::Describe(p)); }
	}
	namespace Promises
	{
		bool WasKept(RE::FormID, const Promise&, std::chrono::seconds) { return false; }
	}
	namespace TurnPipeline
	{
		using Clock = std::chrono::steady_clock;
		std::mutex g_lock;
		void RunService(RE::FormID, const std::string& id, Services::Args a, Clock::time_point)
		{
			Did("start " + id + (a.free ? " free" : ""));
		}
		void RunGift(RE::FormID, std::vector<Promises::Gift> gifts, Clock::time_point)
		{
			for (auto& g : gifts) {
				Did(g.gold > 0 ? std::format("gift {} gold", g.gold) : g.item.empty() ? "gift ?"s : "gift " + g.item);
			}
		}
		void RunPromise(RE::FormID, const std::string&, const Promises::Promise& p, Clock::time_point) { Did(std::format("promise {} ({})", Promises::Describe(p), p.when)); }
	}
}

#include "checks.inl"

#include "turn.inl"

using namespace MundaneMatters;

const std::unordered_set<std::string>& TurnPipeline::ItemWords()
{
	static const std::unordered_set<std::string> words;
	return words;
}

namespace
{
	int g_failed = 0, g_checked = 0;

	struct Turn
	{
		const char* player;
		const char* npc;
		const char* answer;  // the classifier's, as JSON
		const char* want;    // what may come of it, "; " between; "" = nothing
	};

	void Run(const char* name, std::initializer_list<const char*> services, std::initializer_list<Turn> turns)
	{
		for (auto& t : turns) {
			g_did.clear();
			Pledges::g_pledges.clear();
			TurnPipeline::g_lastMove.clear();
			TurnPipeline::OnReply(1, "Hulda", TurnPipeline::Clock::now(), { services.begin(), services.end() }, true, t.player, t.npc, "[]", t.answer, true);
			for (auto& p : Pledges::g_pledges) {
				Did("pledge " + p.type + " " + (p.type == "pay" ? std::to_string(p.gold) : p.item));
			}
			std::string got;
			for (auto& d : g_did) {
				got += (got.empty() ? "" : "; ") + d;
			}
			++g_checked;
			if (got != t.want) {
				++g_failed;
				std::cout << std::format("FAIL {}: \"{}\" / \"{}\" set off [{}], not [{}] (read as \"{}\" / \"{}\")\n", name, t.player, t.npc, got, t.want,
					Phrases::English(t.player), Phrases::English(t.npc));
			}
		}
	}
}

int main(int argc, char** argv)
{
	if (argc < 2 || Phrases::Load(argv[1]) != 1) {
		return 2;
	}
	constexpr auto kRoom = R"({"request":"rent_room","response":"accept","confidence":"high","price":10})";
	constexpr auto kTrade = R"({"request":"trade","response":"accept","confidence":"high"})";
	constexpr auto kFollow = R"({"request":"follow","response":"accept","confidence":"high"})";
	constexpr auto kStew = R"({"request":"none","promises":[{"type":"give_item","item":"Eintopf","when":"now"}]})";
	constexpr auto kStewEnglish = R"({"request":"none","promises":[{"type":"give_item","item":"stew","when":"now"}]})";
	constexpr auto kMead = R"({"request":"none","player_promises":[{"type":"bring","item":"Met","what":"bring them mead","in_hours":24,"when":"later"}]})";
	constexpr auto kMeadEnglish = R"({"request":"none","player_promises":[{"type":"bring","item":"mead","what":"bring them mead","in_hours":24,"when":"later"}]})";

	Run("a clear yes", { "rent_room", "trade", "follow" }, {
		{ "I need a room.", "Of course, ten gold.", kRoom, "start rent_room" },
		{ "Ich brauche ein Zimmer.", "Natürlich, zehn Gold.", kRoom, "start rent_room" },
		{ "Zeig mir your wares, bitte.", "Sieh dich um.", kTrade, "start trade" },
		{ "Follow me.", "Right behind you.", kFollow, "start follow" },
		{ "Folge mir.", "Ich bin direkt hinter dir.", kFollow, "start follow" },
	});
	Run("the player's no stands", { "rent_room", "trade", "follow" }, {
		{ "No thanks.", "Very well.", kRoom, "" },
		{ "Nein, danke.", "Wie du willst.", kRoom, "" },
		{ "Lieber nicht.", "Wie du willst.", kTrade, "" },
		{ "No thanks.", "Here, have some stew.", kStewEnglish, "" },
		{ "Nein danke.", "Hier, nimm etwas Eintopf.", kStew, "" },
		{ "Danke, aber nein.", "Wie du willst.", kRoom, "" },
		{ "Nein, bitte nicht.", "Wie du willst.", kRoom, "" },
		{ "Bitte nicht!", "Wie du willst.", kTrade, "" },
		{ "Bloß nicht!", "Wie du willst.", kRoom, "" },
		{ "Folge mir nicht.", "Wie du willst.", kFollow, "" },
		{ "I'm not hungry.", "Here, have some stew.", kStewEnglish, "" },
		{ "Ich habe keinen Hunger.", "Hier, nimm Eintopf.", kStew, "" },
	});
	Run("a no the classifier reports", { "rent_room" }, {
		{ "I need a room.", "We're full.", R"({"request":"rent_room","response":"refuse","confidence":"high"})", "" },
		{ "Ich brauche ein Zimmer.", "Wir sind voll.", R"({"request":"rent_room","response":"refuse","confidence":"high"})", "" },
		{ "Ich brauche ein Zimmer.", "Nur wenn du mir hilfst.", R"({"request":"rent_room","response":"counter","confidence":"high"})", "" },
	});
	Run("only a service they have", { "trade" }, {
		{ "Ich brauche ein Zimmer.", "Natürlich.", kRoom, "" },
		{ "I need a room.", "Of course.", kRoom, "" },
		{ "Kannst du zaubern?", "Ja.", R"({"request":"zaubern","response":"accept","confidence":"high"})", "" },
		{ "Zeig mir deine Waren.", "Gern.", R"({"request":"trade","response":"accept","confidence":"low"})", "" },
	});
	Run("nobody asked for it", { "follow", "company", "move_in" }, {
		{ "Schönes Wetter heute.", "Ja, sehr schön.", kFollow, "" },
		{ "Nice weather.", "It is.", kFollow, "" },
		{ "Schönes Wetter heute.", "Ja.", R"({"request":"company","response":"accept","confidence":"high"})", "" },
		{ "Schönes Haus.", "Danke.", R"({"request":"move_in","response":"accept","confidence":"high"})", "" },
	});
	Run("what the NPC gives must be said", {}, {
		{ "Ich habe Hunger.", "Hier, nimm etwas Eintopf.", kStew, "promise Eintopf (now)" },
		{ "I'm hungry.", "Here, have some stew.", kStewEnglish, "promise stew (now)" },
		{ "Wie geht es dir?", "Gut, danke.", kStew, "" },
		{ "Danke.", "Meine Tür steht dir immer offen.", R"({"request":"none","promises":[{"type":"give_key","when":"now"}]})", "" },
		{ "Danke.", "Bis bald.", R"({"request":"none","promises":[{"type":"give_gold","gold":100,"when":"now"}]})", "" },
		{ "Danke.", "Hier sind zehn Gold für dich.", R"({"request":"none","promises":[{"type":"give_gold","gold":10,"when":"now"}]})", "promise 10 gold (now)" },
	});
	Run("what the player promises must be firm", {}, {
		{ "I'll bring you mead tomorrow.", "Thank you.", kMeadEnglish, "pledge bring mead" },
		{ "Ich bringe dir morgen Met.", "Danke dir.", kMead, "pledge bring Met" },
		{ "Vielleicht bringe ich dir morgen Met.", "Danke dir.", kMead, "" },
		{ "Maybe I'll bring you mead.", "Thank you.", kMeadEnglish, "" },
		{ "Falls ich es schaffe, bringe ich dir Met.", "Danke dir.", kMead, "" },
		{ "Mal sehen.", "Danke dir.", kMead, "" },
		{ "Vllt bring ich dir Met.", "Danke dir.", kMead, "" },
		{ "Ich bring dir unter Umständen Met.", "Danke dir.", kMead, "" },
		{ "Ich bringe dir gegebenenfalls Met.", "Danke dir.", kMead, "" },
		{ "Ich bringe dir bei Gelegenheit Met.", "Danke dir.", kMead, "" },
		{ "Ich würde dir gern Met bringen.", "Danke dir.", kMead, "" },
		{ "Ich bringe dir morgen keinen Met.", "Schade.", kMead, "" },
		{ "Nein, danke.", "Schade.", kMead, "" },
		{ "Bringe ich dir morgen Met?", "Ja bitte.", kMead, "" },
		{ "Ich zahle dir fünfzig Gold zurück.", "Gut.", R"({"request":"none","player_promises":[{"type":"pay","gold":50}]})", "pledge pay 50" },
		{ "Ich gebe dir morgen mehr Gold.", "Gut.", R"({"request":"none","player_promises":[{"type":"pay","gold":50}]})", "pledge pay 0" },
		{ "Okay, tschüss.", "Bis bald.", kMead, "" },
		{ "Okay, gehen wir zusammen jagen.", "Gern.", R"({"request":"none","player_promises":[{"type":"bring","item":"Fleisch"}]})", "" },
		{ "Ich mache das.", "Gut.", R"({"request":"none","player_promises":[{"type":"other","what":"be kind"}]})", "" },
		{ "Ich verspreche es.", "Gut.", R"({"request":"none","player_promises":[{"type":"other","what":"be kind"}]})", "pledge other " },
		{ "Ich helfe dir.", "Gut.", R"({"request":"none","player_promises":[{"type":"visit","what":"visit them"}]})", "" },
	});
	Run("the player's gifts", {}, {
		{ "Hier, nimm diesen Met.", "Oh, danke!", R"({"request":"none","player_gives":[{"item":"Met","qty":1}]})", "gift Met" },
		{ "Here, have this mead.", "Oh, thanks!", R"({"request":"none","player_gives":[{"item":"mead","qty":1}]})", "gift mead" },
		{ "Hier, das ist für dich.", "*nimmt das Buch*", R"({"request":"none","player_gives":[{"item":"Buch","qty":1}]})", "gift ?" },
		{ "Hier, 50 Münzen.", "Danke.", R"({"request":"none","player_gives":[{"item":"50 Münzen"}]})", "gift 50 gold" },
		{ "Here, 50 coins.", "Thanks.", R"({"request":"none","player_gives":[{"item":"50 coins"}]})", "gift 50 gold" },
	});
	Run("an answer that is no use", { "trade" }, {
		{ "Zeig mir deine Waren.", "Gern.", "Sorry, I can't help with that.", "" },
		{ "Zeig mir deine Waren.", "Gern.", "```json\n{\"request\":\"trade\",\"response\":\"accept\",\"confidence\":\"high\"}\n```", "start trade" },
		{ "Zeig mir deine Waren.", "Gern.", R"({"request":null,"promises":"none","player_gives":5,"player_promises":"x"})", "" },
	});

	std::cout << g_checked << " classifier answers, " << (g_failed ? std::format("{} FAILED\n", g_failed) : "ALL OK\n"s);
	return g_failed ? 1 : 0;
}
