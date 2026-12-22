#pragma once

#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

// Other languages. The checks all over the plugin look for English phrases ("no thanks", "wait here").
// Here a line in another language is put into those English words first, phrase by phrase, so the checks
// work as they are: "Nein danke, warte hier" -> "no thanks, wait here". One file per language in
// Data/SKSE/Plugins/MundaneMatters/lang; several can be in use at once, and a line may mix them with
// English. An English line comes back unchanged.
//
// Only for the plugin's own checks: what the AI, the log and the game's dialogue options get is always the
// line as it was said. This is not a translation to show anyone.
namespace MundaneMatters::Phrases
{
	// Reads every language file in the folder; returns how many are in use. Call once, before the first line.
	int Load(const std::filesystem::path& folder);

	// Adds one language from the text of its file. Throws when the file is broken.
	void Add(const std::string& fileText);

	// The line with every phrase we know put into English. Any thread, once loaded.
	std::string English(const std::string& line);

	// A name from the game's data (a place, an item, someone's class) in lower case English, for the checks
	// that go by such names ("Schmied" -> "smith"). Null is empty.
	std::string Name(const char* name);

	// Lower-case words of a text, folded; an apostrophe ends a word ("i'll" -> "i", "ll").
	std::vector<std::string> Words(std::string_view text);

	// Lower case, in a language's plain letters: "Süßkuchen" -> "suesskuchen". For comparing names.
	std::string Fold(std::string_view text);

	// Two folded words for the same thing: another form ("aepfel" / "apfel"), or the end of a compound
	// ("suppe" / "gemuesesuppe").
	bool SameNoun(const std::string& said, const std::string& name);

	// UTF-8, whatever the game's text files were in (Windows-1252 becomes UTF-8).
	std::string Utf8(std::string_view text);
}
