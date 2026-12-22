// src/Confirm.cpp against a fake Magelight: what must never happen is something handed over or paid
// for without exactly one yes. Run: tests/popup/run.sh
#include "Confirm.h"
#include "Shown.h"
#include "Game.h"
#include "MagelightUI_API.h"
#include "SkyrimNetBridge.h"

#include <iostream>

using namespace MundaneMatters;
using namespace MAGELIGHT_API;

namespace
{
	std::mutex g_tasksLock;
	std::deque<std::function<void()>> g_tasks;
	bool g_present = false, g_allow = false, g_busy = false;
	Result g_uiMode = Result::Ok;
	bool g_uiHeld = false, g_visible = false, g_refuse = false;
	int g_stolen = 0;
	std::string g_script;
	int g_notices = 0, g_failed = 0;
	EventFn g_event = nullptr;
	JsListenerFn4 g_listener = nullptr;
	MagelightApi4 g_api{};

	void Pump()
	{
		for (;;) {
			std::function<void()> fn;
			{
				std::scoped_lock l(g_tasksLock);
				if (g_tasks.empty()) {
					return;
				}
				fn = std::move(g_tasks.front());
				g_tasks.pop_front();
			}
			fn();
		}
	}

	void PumpFor(std::chrono::milliseconds t)
	{
		for (const auto end = std::chrono::steady_clock::now() + t; std::chrono::steady_clock::now() < end;) {
			Pump();
			std::this_thread::sleep_for(5ms);
		}
	}

	bool PumpUntil(const std::function<bool()>& ok)
	{
		for (int i = 0; i < 1000 && !ok(); ++i) {
			PumpFor(5ms);
		}
		return ok();
	}

	void Send(Event type)
	{
		EventData e{ type, 7, 0, 0, "" };
		SKSE::GetTaskInterface()->AddTask([e] { g_event(&e, nullptr); });
	}

	void Answer(const std::string& a) { g_listener(7, a.c_str(), nullptr); }

	std::string Ticket()
	{
		const auto from = g_script.find('{');
		return std::to_string(json::parse(g_script.substr(from, g_script.rfind(')') - from))["ticket"].get<std::uint64_t>());
	}

	void Expect(bool ok, const char* what)
	{
		std::cout << (ok ? "ok   " : "FAIL ") << what << "\n";
		g_failed += !ok;
	}

	struct Asked
	{
		int calls = 0;
		Confirm::Choice last = Confirm::Choice::kTimeout;
	};

	std::shared_ptr<Asked> Ask(const std::string& title)
	{
		auto a = std::make_shared<Asked>();
		Confirm::Offer o;
		o.title = title;
		o.seconds = 0;
		Confirm::Ask(o, [a](Confirm::Choice c) { ++a->calls; a->last = c; });
		return a;
	}

	bool Open() { return PumpUntil([] { return g_visible && g_uiHeld; }); }
}

HMODULE GetModuleHandleW(const wchar_t* name) { return g_present && std::wstring_view(name) == L"Magelight.dll" ? &g_api : nullptr; }
FARPROC GetProcAddress(HMODULE, const char*)
{
	return reinterpret_cast<void*>(+[](std::uint32_t v) -> void* { return v == 4 ? &g_api : nullptr; });
}
unsigned GetModuleFileNameW(HMODULE, wchar_t* out, unsigned) { std::wcscpy(out, L"/game/SkyrimSE.exe"); return 18; }

namespace SKSE
{
	void TaskInterface::AddTask(std::function<void()> fn) { std::scoped_lock l(g_tasksLock); g_tasks.push_back(std::move(fn)); }
	TaskInterface* GetTaskInterface() { static TaskInterface t; return &t; }
	std::optional<std::filesystem::path> log::log_directory() { return std::nullopt; }
}
namespace MundaneMatters
{
	void Game::Notify(const std::string&) { ++g_notices; }
	bool SkyrimNet::ConfigBool(const char* path, bool fallback) { return std::string_view(path) == "features.confirm_unavailable" ? g_allow : fallback; }
}

int main()
{
	g_api.hostVersion = "1.11.0";
	g_api.RegisterMod = [](const ModDesc* d, ModId* out) { g_event = d->onEvent; *out = 3; return Result::Ok; };
	g_api.CreateViewEx = [](ModId, const ViewDesc*, ViewId* out) { *out = 7; return Result::Ok; };
	g_api.RegisterJSListenerEx = [](ViewId, const char*, JsListenerFn4 cb, void*) { g_listener = cb; return Result::Ok; };
	g_api.SetEscapeCapture = [](ViewId, bool) { return Result::Ok; };
	g_api.GetLastErrorMessage = [](ModId) { return "test"; };
	g_api.IsViewValid = [](ViewId) { return true; };
	g_api.IsUIModeActive = [] { return g_busy || g_uiHeld; };
	g_api.ShowView = [](ViewId, bool on) { g_visible = on; };
	g_api.InvokeJS = [](ViewId, const char* s) { g_script = s; };
	g_api.RequestUIMode = [](ViewId, std::uint32_t flags) {
		if (g_stolen > 0) {  // another page takes the keyboard between the look and the request
			--g_stolen;
			return flags & kUIModeFlagQueue ? Result::Ok : Result::Busy;
		}
		if (g_refuse) {
			Send(Event::UIModeRefused);
			return Result::Ok;
		}
		if (g_uiMode == Result::Ok) {
			g_uiHeld = true;
			Send(Event::UIModeEntered);
		}
		return g_uiMode;
	};
	g_api.ReleaseUIMode = [](ModId) {
		if (g_uiHeld) {
			g_uiHeld = false;
			Send(Event::UIModeExited);
		}
		return Result::Ok;
	};
	g_api.PostGameTask = [](GameTaskFn fn, void* user) { SKSE::GetTaskInterface()->AddTask([fn, user] { fn(user); }); return Result::Ok; };

	using Confirm::Choice;
	using Confirm::Gate;

	Expect(!Confirm::Init() && !Confirm::Available(), "no Magelight: unavailable");
	Expect(Confirm::Check(true, "Buy") == Gate::kStop && g_notices == 1, "no Magelight: stops by default, with a notice");
	Expect(Confirm::Check(false, "Buy") == Gate::kGo && g_notices == 1, "a confirmation switched off goes ahead");
	g_allow = true;
	Expect(Confirm::Check(true, "Buy") == Gate::kGo, "no Magelight: goes ahead when the setting allows it");
	g_allow = false;
	Expect(Ask("Buy")->calls == 0, "asking without Magelight answers nothing");

	g_present = true;
	Expect(Confirm::Init() && Confirm::Check(true, "Buy") == Gate::kAsk, "available before the page has loaded");

	auto a = Ask("Buy");
	Expect(Open(), "shown, with the keyboard");
	const auto first = Ticket();
	Answer(first + "|accept");
	Answer(first + "|accept");
	PumpFor(50ms);
	Expect(a->calls == 1 && a->last == Choice::kAccept, "a doubled accept counts once");
	Expect(!g_visible && !g_uiHeld, "closed, keyboard given back");

	a = Ask("Sell");
	Expect(Open(), "second popup shown");
	Answer(first + "|accept");
	Answer("accept");
	PumpFor(50ms);
	Expect(a->calls == 0, "an old or ticketless answer doesn't answer the next popup");
	Answer(Ticket() + "|decline");
	PumpFor(50ms);
	Expect(a->calls == 1 && a->last == Choice::kDecline, "declined");

	a = Ask("Give");
	Open();
	Answer(Ticket() + "|pick:1F:3");
	PumpFor(50ms);
	Expect(a->last == Choice::kAccept && Confirm::LastPick() == std::pair<RE::FormID, std::int32_t>{ 0x1F, 3 }, "picker: item and amount");

	Shown::Add("German", { { "Buy", "Kaufen" }, { "How many", "Wie viele" } });
	Shown::Follow([] { return std::string("German"); });
	a = Ask("Buy");
	Expect(Open() && g_script.contains("\"title\":\"Kaufen\"") && g_script.contains("\"How many\":\"Wie viele\""), "in the game's language");
	Shown::Follow(nullptr);
	PumpFor(30ms);
	g_api.ReleaseUIMode(3);
	PumpFor(50ms);
	Expect(a->calls == 1 && a->last == Choice::kTimeout, "closed from outside: a no");
	Expect(g_notices == 1, "and no note about it");

	g_stolen = 1;
	a = Ask("Buy");
	Expect(PumpUntil([] { return g_stolen == 0; }) && !g_visible && !g_uiHeld, "chat opened at the last moment: nothing shown, nothing queued");
	Expect(Open() && a->calls == 0, "asked again once the keyboard is free");
	Answer(Ticket() + "|decline");
	PumpFor(50ms);

	g_refuse = true;
	a = Ask("Buy");
	Expect(PumpUntil([&] { return a->calls > 0; }) && a->last == Choice::kTimeout && !g_visible && g_notices == 2, "refused after asking: a no, with a note");
	g_refuse = false;

	g_uiMode = Result::Denied;
	a = Ask("Buy");
	Expect(PumpUntil([&] { return a->calls > 0; }) && a->last == Choice::kTimeout && !g_visible && g_notices == 3, "keyboard denied: a no, with a note");
	g_uiMode = Result::Ok;

	g_busy = true;
	a = Ask("Buy");
	PumpFor(1500ms);
	Expect(!g_visible && a->calls == 0, "waits while another page has the keyboard");
	g_busy = false;
	Expect(Open(), "and shows once it is free");
	auto b = Ask("Sell");
	const auto stale = Ticket();
	Confirm::Reset();
	Answer(stale + "|accept");
	PumpFor(1200ms);
	Expect(a->calls == 0 && b->calls == 0 && !g_visible, "a loaded save drops the open and the queued popup");

	a = Ask("Buy");
	b = Ask("Sell");
	Open();
	Send(Event::ViewLoadFailed);
	PumpFor(50ms);
	Expect(a->calls == 1 && a->last == Choice::kTimeout && g_notices == 4, "page failed to load: a no, with a note");
	Expect(PumpUntil([&] { return b->calls > 0; }) && b->last == Choice::kTimeout && !g_visible && !g_uiHeld && g_notices == 5, "and the one queued behind it: a no, without taking the keyboard");
	Expect(Confirm::Check(true, "Buy") == Gate::kStop, "and the next one stops");
	Send(Event::ViewDomReady);
	Pump();
	Expect(Confirm::Check(true, "Buy") == Gate::kAsk, "a page that loads after all is asked again");
	Send(Event::RenderDead);
	Pump();
	Expect(!Confirm::Available(), "renderer stopped: unavailable");

	std::cout << (g_failed ? "FAILED\n" : "ALL OK\n");
	std::cout.flush();
	std::_Exit(g_failed ? 1 : 0);  // detached watchers may still be sleeping
}
