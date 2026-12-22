#pragma once

#include <functional>
#include <map>
#include <string>

// What the player reads and says in another language: notices, popups, the Promises Book, the lines spoken for
// them. The code writes English; on its way out a text is looked up in the "shown" part of a language file
// (see Phrases.h): "{} gave you {}." -> "{} hat Euch {} gegeben.". What fills the {} is looked up the same
// way, names stay. A text that isn't in the file is shown in English.
//
// Never for what the AI, its memories or the log get: those stay English.
namespace MundaneMatters::Shown
{
	// Adds a language's texts, English -> its own. In the translation {} takes the next piece, {0}, {1} a
	// certain one.
	void Add(const std::string& language, const std::map<std::string, std::string>& texts);

	// Asked before a text is shown: the language wanted ("German"). Unknown or empty: English.
	void Follow(std::function<std::string()> language);

	std::string Text(const std::string& english);
}
