#pragma once

// Accept/decline popup for paid services and follow/escort (Magelight view Data/Magelight/MundaneMatters/views/popup).
namespace MundaneMatters::Confirm
{
	struct Offer
	{
		std::string title;   // "Rent a room"
		std::string npc;     // "Hulda"
		std::string detail;  // "A bed for the night"
		std::int32_t price = 0;
		std::int32_t playerGold = 0;
		std::int32_t seconds = 15;  // 0 = no timer: waits for the player (gifts)
		bool showPrice = true;  // false for things that cost nothing (follow, escort)
		bool receive = false;   // the player is paid this price (selling), not paying it
		std::string hint;       // picker: the line under the list; empty = "Click an item, then Give."
		std::string acceptLabel;  // the player's line on the buttons ("Yes, lead the way"); empty = "Accept"
		std::string declineLabel;
		std::string altLabel;     // a third button ("Dissolve"); empty = none. Answers kAlt
		std::string chosenText;   // picker: "Giving: " before the chosen item's name
		bool verbatim = false;    // the detail is the game's own line, not a text of ours to translate
		bool rowsAreTexts = false;  // picker: the rows are texts of ours, not names
		bool silentRefuse = true; // yes/no popups: a "Refuse silently" button (no altLabel): answers kTimeout,
		                          // a no with nothing said in the player's name
		// SeverActions' own popups that ask the same thing ("travel", "payment", "trade", "debt", "arrest",
		// "bounty", "retainer", ...): when one of them was up a moment ago, the player has been asked
		// already, and this popup isn't shown (answers kTimeout).
		std::vector<std::string> sameAs;

		// Picker mode: the player chooses one of these (and how many) instead of a plain yes/no.
		struct Item
		{
			RE::FormID id = 0;
			std::string name;
			std::int32_t count = 1;
			std::int32_t value = 0;
			bool equipped = false;
			std::string note;  // shown on the right instead of the value ("due tomorrow")
		};
		std::vector<Item> pick;
	};

	enum class Choice
	{
		kAccept,
		kDecline,  // the player clicked Decline
		kAlt,      // the third button (altLabel)
		kTimeout   // nobody answered: treated as "no", but nothing is said in the player's name
	};

	// Creates the view. Call on kDataLoaded. False when Magelight is missing or too old.
	bool Init();
	// The popup can be asked for. True before its page has loaded (showing it loads it); false once the
	// page failed to load or Magelight's renderer died.
	bool Available();

	// The game's Data folder: from the game's exe, not the working directory.
	std::filesystem::path DataFolder();

	// Game thread. What to do about something that wants a yes first.
	enum class Gate
	{
		kAsk,   // show the popup
		kGo,    // do it: this confirmation is switched off, or "Go Ahead Without Popup" is on
		kStop   // don't: a popup is wanted but can't be shown (the player got a notice)
	};
	// wanted: this confirmation's own switch. title: what it is about, for the notice ("Buy").
	Gate Check(bool wanted, const std::string& title);

	// The notice alone, for a picker that has nothing to go ahead with.
	void NoteMissing(const std::string& title);

	// Game thread. Shows the popup; `done(choice)` runs on the game thread once the player
	// answers or the timer runs out. While another popup is open it waits its turn (up to 3
	// queued). False only when the popup is unavailable or the queue is full.
	bool Ask(const Offer& offer, std::function<void(Choice)> done);

	// A one-off tip about a feature that's easy to miss (popup: "Got it" / "Don't show again"). Shown each
	// time it's called until the player picks "Don't show again" (remembered next to the log, per install).
	// Game thread.
	void Tip(const std::string& id, const std::string& title, const std::string& text);

	// After a picker popup answered kAccept / kAlt: what was chosen and how many. Game thread.
	std::pair<RE::FormID, std::int32_t> LastPick();

	// A save was loaded: drop open and queued popups (they belong to the other timeline).
	void Reset();

	// Any thread. An NPC just spoke: for a while, watch which of SeverActions' popups come up, so a
	// popup of ours for the same thing can stand down (Offer::sameAs).
	void WatchOthers();

	// Any thread. SeverActions' popup of this kind ("travel", "payment", ...) was up within the last minute.
	bool OtherAskedRecently(const std::string& kind);
}
