#include "Confirm.h"

#include <charconv>
#include <filesystem>
#include <fstream>
#include <memory>

#include "Game.h"
#include "MagelightUI_API.h"
#include "Papyrus.h"
#include "PrismaUI_API.h"
#include "Shown.h"
#include "SkyrimNetBridge.h"

namespace MundaneMatters::Confirm
{
	bool Show(const Offer& offer, std::function<void(Choice)> done);

	namespace
	{
		using Clock = std::chrono::steady_clock;

		constexpr auto kMinMagelight = MAGELIGHT_API::PackVersion(1, 5, 0);

		const MAGELIGHT_API::MagelightApi4* g_ui = nullptr;
		MAGELIGHT_API::ModId g_mod = 0;
		MAGELIGHT_API::ViewId g_view = 0;
		std::atomic_bool g_broken{ false };  // the page didn't load, or Magelight's renderer died

		// Not our host: only asked whether one of its views has the keyboard (SkyrimNet's chat box can
		// run on either host, and neither sees the other's focus).
		PRISMA_UI_API::IVPrismaUI1* g_prisma = nullptr;

		std::mutex g_lock;
		std::function<void(Choice)> g_done;  // set while a popup is open
		std::pair<RE::FormID, std::int32_t> g_lastPick{ 0, 0 };
		std::uint64_t g_ticket = 0;        // identifies the open popup (guards the fallback timer)
		std::uint64_t g_shown = 0;         // the ticket last put on screen
		std::uint64_t g_entered = 0;       // the one that got the cursor and keyboard
		std::string g_openKey;             // title + NPC of the open popup (the same one isn't asked twice)
		bool g_silentAlt = false;          // the open popup's third button is "Refuse silently"

		std::string KeyOf(const Offer& o)
		{
			return o.title + "|" + o.npc;
		}

		// ---- SeverActions' popups (Magelight prompts) ----
		// Its actions run on the NPC's line, ours after it has been spoken: what it asked first, ours
		// doesn't ask again. Watched for a while after each NPC line and while ours waits to show.
		struct OtherPrompt
		{
			const char* kind;
			const char* script;
			const char* fn;
		};
		constexpr std::array<OtherPrompt, 10> kOtherPrompts{ {
			{ "travel", "SeverActionsNativeExt", "Magelight_IsTravelPromptOpen" },
			{ "payment", "SeverActionsNative", "Magelight_IsPaymentPromptOpen" },
			{ "trade", "SeverActionsNativeExt", "Magelight_IsTradePromptOpen" },
			{ "debt", "SeverActionsNativeExt2", "Magelight_IsDebtPromptOpen" },
			{ "arrest", "SeverActionsNative", "Magelight_IsArrestPromptOpen" },
			{ "bounty", "SeverActionsNativeExt", "Magelight_IsBountyPromptOpen" },
			{ "brawl", "SeverActionsNative", "Magelight_IsBrawlPromptOpen" },
			{ "challenge", "SeverActionsNativeExt2", "Magelight_IsChallengePromptOpen" },
			{ "commission", "SeverActionsNativeExt", "Magelight_IsCommissionPromptOpen" },
			{ "retainer", "SeverActionsNativeExt", "Magelight_IsRetainerAssignPromptOpen" },
		} };
		constexpr auto kOtherRemembered = 60s;  // seen up this recently: it asked about this exchange

		std::mutex g_otherLock;
		std::unordered_map<std::string, Clock::time_point> g_otherSeen;  // kind -> last seen open
		Clock::time_point g_watchUntil{};
		bool g_watching = false;
		bool g_otherMissing = false;  // SeverActions' natives aren't there: nothing to watch

		// Game thread: asks each of them whether it is up now.
		void PollOthers()
		{
			for (auto& p : kOtherPrompts) {
				const std::string kind = p.kind;
				const bool called = Papyrus::CallStatic(p.script, p.fn, [kind](const RE::BSScript::Variable& v) {
					if (v.IsBool() && v.GetBool()) {
						std::scoped_lock l(g_otherLock);
						auto it = g_otherSeen.find(kind);
						const bool fresh = it == g_otherSeen.end() || Clock::now() - it->second > 5s;
						g_otherSeen[kind] = Clock::now();
						if (fresh) {
							logger::info("confirm popup: SeverActions' {} popup is up", kind);
						}
					}
				});
				if (!called) {
					std::scoped_lock l(g_otherLock);
					if (!g_otherMissing) {
						logger::info("confirm popup: SeverActions' {} could not be asked; its popups aren't watched", p.fn);
					}
					g_otherMissing = true;
					return;
				}
			}
		}

		void Watch(Clock::duration forHowLong)
		{
			std::scoped_lock l(g_otherLock);
			if (g_otherMissing) {
				return;
			}
			g_watchUntil = (std::max)(g_watchUntil, Clock::now() + forHowLong);
			if (g_watching) {
				return;
			}
			g_watching = true;
			std::thread([] {
				for (;;) {
					SKSE::GetTaskInterface()->AddTask(PollOthers);
					std::this_thread::sleep_for(600ms);
					std::scoped_lock l(g_otherLock);
					if (Clock::now() > g_watchUntil || g_otherMissing) {
						g_watching = false;
						return;
					}
				}
			}).detach();
		}

		// One of `kinds` was up within the last minute (empty: none).
		std::string OtherAsked(const std::vector<std::string>& kinds)
		{
			std::scoped_lock l(g_otherLock);
			for (auto& k : kinds) {
				if (auto it = g_otherSeen.find(k); it != g_otherSeen.end() && Clock::now() - it->second < kOtherRemembered) {
					return k;
				}
			}
			return {};
		}

		// Any of them up right now (seen in the last couple of polls).
		bool OtherUpNow()
		{
			std::scoped_lock l(g_otherLock);
			return std::ranges::any_of(g_otherSeen, [](auto& kv) { return Clock::now() - kv.second < 1500ms; });
		}

		// Popups asked for while one is open ("a room please, and here's a tip"): shown in turn.
		struct Queued
		{
			Offer offer;
			std::function<void(Choice)> done;
			std::chrono::steady_clock::time_point at = std::chrono::steady_clock::now();
		};
		// A queued popup older than this is about a moment that has passed (the NPC walked off,
		// a save was loaded): it expires as unanswered instead of popping up out of nowhere.
		constexpr auto kQueuedLifetime = 60s;
		std::deque<Queued> g_queue;
		constexpr std::size_t kMaxQueued = 3;

		// Game thread: gives the cursor and keyboard back and hides the page.
		void Close()
		{
			if (g_ui && g_ui->IsViewValid(g_view)) {
				g_ui->ReleaseUIMode(g_mod);
				g_ui->ShowView(g_view, false);
			}
		}

		// Closes the popup and runs its callback once, whoever answers first (JS, timer, fallback).
		void Finish(std::uint64_t ticket, Choice choice)
		{
			std::function<void(Choice)> done;
			{
				std::scoped_lock l(g_lock);
				if (!g_done || ticket != g_ticket) {
					return;
				}
				done = std::move(g_done);
				g_done = nullptr;
			}
			SKSE::GetTaskInterface()->AddTask([done = std::move(done), choice] {
				Close();
				done(choice);
				// Next one waiting, if any; stale ones expire unanswered.
				for (;;) {
					std::optional<Queued> next;
					{
						std::scoped_lock l(g_lock);
						if (g_queue.empty() || g_done) {
							break;
						}
						next = std::move(g_queue.front());
						g_queue.pop_front();
					}
					if (std::chrono::steady_clock::now() - next->at > kQueuedLifetime) {
						logger::info("confirm popup: '{}' expired in the queue", next->offer.title);
						next->done(Choice::kTimeout);
						continue;
					}
					Show(next->offer, std::move(next->done));
					break;
				}
			});
		}

		// Game thread. JS: window.mundaneMattersChoice("<ticket>|accept" | "...|decline" | "...|timeout" | ...)
		void OnChoice(const std::string& arg)
		{
			const auto bar = arg.find('|');
			std::uint64_t ticket = 0;
			if (bar == std::string::npos || std::from_chars(arg.data(), arg.data() + bar, ticket).ptr != arg.data() + bar) {
				logger::warn("confirm popup: answer without a ticket ignored: {}", arg);
				return;
			}
			const std::string choice = arg.substr(bar + 1);
			{
				std::scoped_lock l(g_lock);
				if (!g_done || ticket != g_ticket) {
					return;  // answered already, or a popup from before a save was loaded
				}
			}
			logger::info("confirm popup: {}", choice);
			// Picker: "pick:<formid hex>:<qty>" (accept) or "alt:<formid hex>:<qty>" (the third button)
			if (choice.starts_with("pick:") || choice.starts_with("alt:")) {
				const bool alt = choice.starts_with("alt:");
				RE::FormID id = 0;
				std::int32_t qty = 1;
				try {
					const auto rest = choice.substr(alt ? 4 : 5);
					const auto colon = rest.find(':');
					id = static_cast<RE::FormID>(std::stoul(rest.substr(0, colon), nullptr, 16));
					qty = colon == std::string::npos ? 1 : std::stoi(rest.substr(colon + 1));
				} catch (...) {
					id = 0;
				}
				{
					std::scoped_lock l(g_lock);
					g_lastPick = { id, (std::max)(1, qty) };
				}
				Finish(ticket, !id ? Choice::kDecline : alt ? Choice::kAlt : Choice::kAccept);
				return;
			}
			bool silent = false;
			{
				std::scoped_lock l(g_lock);
				silent = g_silentAlt;
			}
			// "Refuse silently": a no, with nothing said in the player's name (what callers do on a timeout).
			Finish(ticket, choice == "accept" ? Choice::kAccept : choice == "decline" ? Choice::kDecline : choice == "alt" && !silent ? Choice::kAlt : Choice::kTimeout);
		}

		// Magelight's render thread, mid-frame: copy and hand over, nothing else is safe here.
		void OnChoiceJs(MAGELIGHT_API::ViewId, const char* arg, void*)
		{
			auto copy = std::make_unique<std::string>(arg ? arg : "");
			if (g_ui->PostGameTask([](void* p) { OnChoice(*std::unique_ptr<std::string>(static_cast<std::string*>(p))); }, copy.get()) == MAGELIGHT_API::Result::Ok) {
				copy.release();
			}
		}

		// The open popup can't be answered any more: a no, with nothing said in the player's name.
		// tell: the player gets a note (not when they closed it themselves).
		void GiveUp(const char* why, bool tell = true)
		{
			std::uint64_t ticket;
			std::string title;
			{
				std::scoped_lock l(g_lock);
				if (!g_done) {
					return;
				}
				ticket = g_ticket;
				title = g_openKey.substr(0, g_openKey.find('|'));
			}
			logger::warn("confirm popup: {}; counts as unanswered", why);
			if (tell) {
				Game::Notify(std::format("{}: not done, the popup couldn't be shown.", title));
			}
			Finish(ticket, Choice::kTimeout);
		}

		// Game thread (Magelight's default).
		void OnEvent(const MAGELIGHT_API::EventData* ev, void*)
		{
			using MAGELIGHT_API::Event;
			if (ev->type == Event::RenderDead) {
				g_broken = true;
				GiveUp("Magelight's renderer stopped");
				return;
			}
			if (ev->view != g_view) {
				return;
			}
			switch (ev->type) {
			case Event::ViewDomReady:
				g_broken = false;
				logger::info("confirm view ready");
				break;
			case Event::ViewLoadFailed:
				g_broken = true;
				logger::error("confirm view didn't load: {}", ev->detail ? ev->detail : "");
				GiveUp("its page didn't load");
				break;
			case Event::UIModeEntered:
				{
					std::scoped_lock l(g_lock);
					g_entered = g_shown;
				}
				break;
			case Event::UIModeRefused:
				GiveUp("Magelight refused it the keyboard");
				break;
			case Event::UIModeExited:
				{
					// Our own closing has cleared g_done by now. A late exit of the popup before this one
					// doesn't count: this one hasn't entered yet.
					std::scoped_lock l(g_lock);
					if (g_entered != g_ticket) {
						break;
					}
				}
				GiveUp("closed from outside (Magelight's toggle key, or a load)", false);
				break;
			default:
				break;
			}
		}

		// UTF-8.
		std::string PagePath()
		{
			const auto page = DataFolder() / L"Magelight" / L"MundaneMatters" / L"views" / L"popup" / L"index.html";
			const auto u = page.u8string();
			return { reinterpret_cast<const char*>(u.data()), u.size() };
		}
	}

	namespace
	{
		// Typing in SkyrimNet's chat box (a Magelight or PrismaUI view), another mod's page, in a menu, or
		// loading: a popup now would steal keystrokes ("e" would accept) or go unseen.
		bool PlayerBusy()
		{
			if ((g_ui && g_ui->IsUIModeActive()) || (g_prisma && g_prisma->HasAnyActiveFocus())) {
				return true;
			}
			auto* ui = RE::UI::GetSingleton();
			if (!ui) {
				return false;
			}
			static const std::array<std::string_view, 16> kMenus{
				"Console", "InventoryMenu", "BarterMenu", "Dialogue Menu", "TweenMenu", "MagicMenu", "ContainerMenu",
				"GiftMenu", "TrainingMenu", "Journal Menu", "MapMenu", "Sleep/Wait Menu", "Crafting Menu", "Book Menu",
				"Lockpicking Menu", "Loading Menu"
			};
			return ui->GameIsPaused() || std::ranges::any_of(kMenus, [ui](std::string_view m) { return ui->IsMenuOpen(m); });
		}

		struct Pending
		{
			std::uint64_t ticket = 0;
			std::string script;
			std::int32_t seconds = 0;
			std::vector<std::string> sameAs;
			std::string title;
			Clock::time_point giveUp;  // busy until then: it expires unanswered
		};

		void WaitThenDisplay(Pending s, Clock::duration first);

		// Game thread.
		void Display(const Pending& s)
		{
			const auto ticket = s.ticket;
			const auto seconds = s.seconds;
			{
				std::scoped_lock l(g_lock);
				if (!g_done || ticket != g_ticket) {
					return;  // answered or replaced meanwhile
				}
				g_shown = ticket;
			}
			// The page or the renderer failed while this one waited: it would hold the keyboard, empty.
			if (!Available()) {
				GiveUp("Magelight can't show it any more");
				return;
			}
			// Looked at again right here, and the keyboard asked for before anything shows: a chat box opened
			// since the last look keeps its keys, and the popup goes back to waiting. Never queued for the
			// keyboard: it would come the moment the chat closes, under a key meant for something else.
			const auto got = PlayerBusy() ? MAGELIGHT_API::Result::Busy : g_ui->RequestUIMode(g_view, MAGELIGHT_API::kUIModeFlagNone);
			if (got == MAGELIGHT_API::Result::Busy) {
				if (Clock::now() > s.giveUp) {
					logger::info("confirm popup: the keyboard stayed taken, expired unanswered");
					Finish(ticket, Choice::kTimeout);
					return;
				}
				WaitThenDisplay(s, 300ms);
				return;
			}
			if (got != MAGELIGHT_API::Result::Ok) {
				GiveUp(g_ui->GetLastErrorMessage(g_mod));
				return;
			}
			g_ui->InvokeJS(g_view, s.script.c_str());
			g_ui->ShowView(g_view, true);
			if (seconds <= 0) {
				return;  // no timer: only the player closes it
			}
			// The page runs the countdown; this backstop covers a page that never answers.
			std::thread([ticket, seconds] {
				std::this_thread::sleep_for(std::chrono::seconds(seconds + 3));
				Finish(ticket, Choice::kTimeout);
			}).detach();
		}

		// Busy (typing in the chat box, a menu, a loading screen): the popup waits, its timer not yet
		// started, until the player is free. Up to a minute; then it expires unanswered.
		void WaitThenDisplay(Pending s, Clock::duration first)
		{
			std::thread([s = std::move(s), first] {
				std::this_thread::sleep_for(first);
				for (;;) {
					// SeverActions asked the same thing meanwhile: the player answers that one.
					if (const auto other = OtherAsked(s.sameAs); !other.empty()) {
						logger::info("confirm popup: '{}' stood down; SeverActions' {} popup asked this already", s.title, other);
						Finish(s.ticket, Choice::kTimeout);
						return;
					}
					auto busy = std::make_shared<std::atomic_int>(-1);
					SKSE::GetTaskInterface()->AddTask([busy] { *busy = PlayerBusy() || OtherUpNow() ? 1 : 0; });
					for (int i = 0; i < 100 && *busy < 0; ++i) {
						std::this_thread::sleep_for(20ms);
					}
					Watch(2s);
					{
						std::scoped_lock l(g_lock);
						if (!g_done || s.ticket != g_ticket) {
							return;  // answered or replaced meanwhile
						}
					}
					if (*busy == 0) {
						break;
					}
					if (Clock::now() > s.giveUp) {
						logger::info("confirm popup: the player stayed busy, expired unanswered");
						Finish(s.ticket, Choice::kTimeout);
						return;
					}
					std::this_thread::sleep_for(300ms);
				}
				SKSE::GetTaskInterface()->AddTask([s] { Display(s); });
			}).detach();
		}
	}

	bool Init()
	{
		using namespace MAGELIGHT_API;
		g_prisma = PRISMA_UI_API::RequestPluginAPI<PRISMA_UI_API::IVPrismaUI1>();
		const auto* api = RequestApi4();
		if (!api) {
			logger::warn("Magelight not found - no popups");
			return false;
		}
		ModDesc mod{};
		mod.size = sizeof(mod);
		mod.modId = "MundaneMatters";
		mod.displayName = "Mundane Matters";
		mod.minHostVersion = kMinMagelight;
		mod.onEvent = OnEvent;
		if (const auto r = api->RegisterMod(&mod, &g_mod); r != Result::Ok) {
			logger::warn("Magelight {} refused to register the popup (result {}; 1.5.0 or newer is needed) - no popups", api->hostVersion, static_cast<int>(r));
			return false;
		}
		const auto page = PagePath();
		ViewDesc view{};
		view.size = sizeof(view);
		view.name = "popup";
		view.htmlPath = page.c_str();
		view.fullscreen = true;
		view.layer = Layer::Popup;
		if (api->CreateViewEx(g_mod, &view, &g_view) != Result::Ok) {
			logger::warn("popup view refused: {} - no popups", api->GetLastErrorMessage(g_mod));
			return false;
		}
		g_ui = api;
		if (api->RegisterJSListenerEx(g_view, "mundaneMattersChoice", OnChoiceJs, nullptr) != Result::Ok) {
			logger::warn("popup listener refused: {} - no popups", api->GetLastErrorMessage(g_mod));
			g_broken = true;
			return false;
		}
		api->SetEscapeCapture(g_view, true);  // the page takes Escape as "no"
		return true;
	}

	std::filesystem::path DataFolder()
	{
		wchar_t exe[MAX_PATH]{};
		GetModuleFileNameW(nullptr, exe, MAX_PATH);
		return std::filesystem::path(exe).parent_path() / L"Data";
	}

	bool Available()
	{
		return g_ui && !g_broken && g_ui->IsViewValid(g_view);
	}

	Gate Check(bool wanted, const std::string& title)
	{
		if (!wanted) {
			return Gate::kGo;
		}
		if (Available()) {
			return Gate::kAsk;
		}
		if (SkyrimNet::ConfigBool("features.confirm_unavailable", false)) {
			logger::info("confirm popup: '{}' goes ahead without its popup (unavailable; allowed in the settings)", title);
			return Gate::kGo;
		}
		NoteMissing(title);
		return Gate::kStop;
	}

	void NoteMissing(const std::string& title)
	{
		logger::warn("confirm popup: '{}' not done, its popup is unavailable", title);
		Game::Notify(std::format("{}: not done, the popup needs Magelight.", title));
	}

	std::pair<RE::FormID, std::int32_t> LastPick()
	{
		std::scoped_lock l(g_lock);
		return g_lastPick;
	}

	void Reset()
	{
		{
			std::scoped_lock l(g_lock);
			g_done = nullptr;
			g_queue.clear();
			++g_ticket;  // any waiter or timer of the old popup finds it gone
		}
		Close();
	}

	void WatchOthers()
	{
		Watch(40s);
	}

	bool OtherAskedRecently(const std::string& kind)
	{
		return !OtherAsked({ kind }).empty();
	}

	void Tip(const std::string& id, const std::string& title, const std::string& text)
	{
		auto dir = SKSE::log::log_directory();
		if (!dir || !Available()) {
			return;
		}
		const auto file = *dir / "MundaneMatters_tips.txt";
		{
			std::ifstream in(file);
			for (std::string line; in && std::getline(in, line);) {
				if (line == id) {
					return;  // "don't show again"
				}
			}
		}
		Offer offer;
		offer.title = title;
		offer.npc = "Tip";
		offer.detail = text;
		offer.showPrice = false;
		offer.seconds = 0;
		offer.silentRefuse = false;
		offer.acceptLabel = "Got it";
		offer.declineLabel = "Don't show again";
		Ask(offer, [file, id](Choice choice) {
			if (choice == Choice::kDecline) {
				std::ofstream out(file, std::ios::app);
				out << id << "\n";
				logger::info("tip '{}': won't be shown again", id);
			}
		});
	}

	bool Ask(const Offer& offer, std::function<void(Choice)> done)
	{
		if (!Available()) {
			return false;
		}
		if (const auto other = OtherAsked(offer.sameAs); !other.empty()) {
			logger::info("confirm popup: '{}' for {} not shown; SeverActions' {} popup asked this already", offer.title, offer.npc, other);
			SKSE::GetTaskInterface()->AddTask([done = std::move(done)] { done(Choice::kTimeout); });
			return true;
		}
		Watch(5s);
		{
			std::scoped_lock l(g_lock);
			// The same popup for the same person, open or waiting (the request repeated, or two mods'
			// lines leading to it): asked once.
			const auto key = KeyOf(offer);
			if ((g_done && g_openKey == key) || std::ranges::any_of(g_queue, [&](const Queued& q) { return KeyOf(q.offer) == key; })) {
				logger::info("confirm popup: '{}' for {} is already up; not asked again", offer.title, offer.npc);
				return true;
			}
			if (g_done) {
				if (g_queue.size() >= kMaxQueued) {
					return false;
				}
				g_queue.push_back({ offer, std::move(done), std::chrono::steady_clock::now() });
				logger::info("confirm popup: queued '{}' behind the open one", offer.title);
				return true;
			}
		}
		return Show(offer, std::move(done));
	}

	bool Show(const Offer& offer, std::function<void(Choice)> done)
	{
		std::uint64_t ticket;
		{
			std::scoped_lock l(g_lock);
			if (g_done) {
				g_queue.push_front({ offer, std::move(done), std::chrono::steady_clock::now() });
				return true;
			}
			g_done = std::move(done);
			ticket = ++g_ticket;
			g_openKey = KeyOf(offer);
			g_silentAlt = offer.pick.empty() && offer.altLabel.empty() && offer.silentRefuse;
		}
		const bool silentAlt = offer.pick.empty() && offer.altLabel.empty() && offer.silentRefuse;

		using MundaneMatters::Shown::Text;
		json data{
			{ "ticket", ticket },
			{ "title", Text(offer.title) },
			{ "npc", Text(offer.npc) },
			{ "detail", offer.verbatim ? offer.detail : Text(offer.detail) },
			{ "price", offer.price },
			{ "gold", offer.playerGold },
			{ "seconds", offer.seconds },
			{ "showPrice", offer.showPrice },
			{ "receive", offer.receive },
			{ "hint", Text(offer.hint) },
			{ "accept", Text(offer.acceptLabel.empty() ? "Accept" : offer.acceptLabel) },
			{ "decline", Text(offer.declineLabel.empty() ? "Decline" : offer.declineLabel) },
			{ "alt", Text(silentAlt ? "Refuse silently" : offer.altLabel) },
			{ "chosen", Text(offer.chosenText.empty() ? "Giving: " : offer.chosenText) },
			{ "items", json::array() },
			{ "words", json::object() }  // the page's own words, by their English
		};
		for (auto* w : { "Click an item, then Give.", "How many", "of", "gold", "(equipped)", "You carry {} gold", "You receive this; you carry {} gold" }) {
			data["words"][w] = Text(w);
		}
		for (auto& it : offer.pick) {
			data["items"].push_back({ { "id", std::format("{:X}", it.id) }, { "name", offer.rowsAreTexts ? Text(it.name) : it.name }, { "count", it.count },
				{ "value", it.value }, { "equipped", it.equipped }, { "note", Text(it.note) } });
		}
		Pending shown;
		shown.ticket = ticket;
		shown.script = std::format("mundaneMattersShow({})", data.dump(-1, ' ', false, json::error_handler_t::replace));
		shown.seconds = offer.seconds;
		shown.sameAs = offer.sameAs;
		shown.title = offer.title;
		shown.giveUp = Clock::now() + 60s;
		Watch(5s);
		// A first look at SeverActions' popups before showing anything.
		WaitThenDisplay(std::move(shown), 700ms);
		return true;
	}
}
