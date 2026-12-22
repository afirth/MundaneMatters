#pragma once

#include <map>
#include <string>

// What the player reads and says in another language: notices, popups, the Promises Book, the lines spoken for
// them. The code writes English; on its way out a text is looked up in the "shown" part of a language file
// (see Phrases.h): "{} gave you {}." -> "{} hat Euch {} gegeben.". What fills the {} is looked up the same
// way, names stay. A text that isn't in the file is shown in English.
//
// Not for the AI's instructions, its memories or the log: those stay English. (A line spoken for the player is
// said in this language, so the AI hears that one, like anything the player types.)
namespace MundaneMatters::Shown
{
	// Adds a language's texts, English -> its own. In the translation {} takes the next piece, {0}, {1} a
	// certain one.
	void Add(const std::string& language, const std::map<std::string, std::string>& texts);

	// The language to show from now on ("German"). Unknown or empty: English.
	void Use(const std::string& language);

	std::string Text(const std::string& english);
}
