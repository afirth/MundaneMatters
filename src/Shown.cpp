#include "Shown.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <optional>
#include <unordered_map>
#include <vector>

namespace MundaneMatters::Shown
{
	namespace
	{
		struct Pattern
		{
			std::vector<std::string> parts;  // the English around the {}
			std::string text;                // in the other language
			std::size_t letters = 0;         // how much of it is fixed: the closest pattern is tried first
		};

		struct Language
		{
			std::unordered_map<std::string, std::string> whole;  // no {} in it
			std::vector<Pattern> patterns;
		};

		std::unordered_map<std::string, Language> g_languages;  // by lower-case name; filled at start, read-only after
		std::atomic<const Language*> g_shown{ nullptr };  // null: English

		std::string Lower(std::string s)
		{
			std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			return s;
		}

		std::vector<std::string> SplitGaps(const std::string& s)
		{
			std::vector<std::string> out;
			std::size_t from = 0;
			for (std::size_t at; (at = s.find("{}", from)) != std::string::npos; from = at + 2) {
				out.push_back(s.substr(from, at - from));
			}
			out.push_back(s.substr(from));
			return out;
		}

		// What stands in the gaps, or nothing when the text isn't this pattern. No gap may be empty.
		std::optional<std::vector<std::string>> Match(const Pattern& p, const std::string& text)
		{
			const auto& last = p.parts.back();
			if (!text.starts_with(p.parts.front()) || !text.ends_with(last)) {
				return std::nullopt;
			}
			std::vector<std::string> gaps;
			std::size_t at = p.parts.front().size();
			for (std::size_t i = 1; i < p.parts.size(); ++i) {
				const bool end = i + 1 == p.parts.size();
				const auto& part = p.parts[i];
				auto next = end ? text.size() - (std::min)(last.size(), text.size()) : text.find(part, at + 1);
				// What comes last is a person, a time or a remark; what stands before it may hold the same words:
				// "Key to Breezehome" to Lydia, "Amulet (old)" (by tomorrow), "Dragonsreach, Whiterun", tomorrow.
				if (i + 2 == p.parts.size() && next != std::string::npos && (part == " to " || part == " (" || part == ", ") && text.size() > last.size()) {
					next = (std::max)(next, text.rfind(part, text.size() - last.size() - 1 - part.size()));
				}
				if (next == std::string::npos || next <= at) {
					return std::nullopt;
				}
				gaps.push_back(text.substr(at, next - at));
				at = next + p.parts[i].size();
			}
			return gaps;
		}

		std::string Fill(const std::string& text, const std::vector<std::string>& gaps)
		{
			std::string out;
			std::size_t next = 0;
			for (std::size_t i = 0; i < text.size(); ++i) {
				if (text[i] == '{') {
					const bool numbered = i + 2 < text.size() && std::isdigit(static_cast<unsigned char>(text[i + 1])) && text[i + 2] == '}';
					if (numbered || (i + 1 < text.size() && text[i + 1] == '}')) {
						const auto n = numbered ? static_cast<std::size_t>(text[i + 1] - '0') : next++;
						out += n < gaps.size() ? gaps[n] : "";
						i += numbered ? 2 : 1;
						continue;
					}
				}
				out += text[i];
			}
			return out;
		}

		std::string In(const Language& l, const std::string& text, int depth)
		{
			if (const auto it = l.whole.find(text); it != l.whole.end()) {
				return it->second;
			}
			if (depth > 3) {
				return text;
			}
			for (auto& p : l.patterns) {
				if (auto gaps = Match(p, text)) {
					for (auto& g : *gaps) {
						g = In(l, g, depth + 1);
					}
					return Fill(p.text, *gaps);
				}
			}
			return text;
		}
	}

	void Add(const std::string& language, const std::map<std::string, std::string>& texts)
	{
		auto& l = g_languages[Lower(language)];
		for (auto& [english, text] : texts) {
			auto parts = SplitGaps(english);
			if (parts.size() == 1) {
				l.whole[english] = text;
				continue;
			}
			std::size_t letters = 0;
			for (auto& p : parts) {
				letters += p.size();
			}
			l.patterns.push_back({ std::move(parts), text, letters });
		}
		std::ranges::stable_sort(l.patterns, [](const Pattern& a, const Pattern& b) { return a.letters > b.letters; });
	}

	void Use(const std::string& language)
	{
		const auto it = g_languages.find(Lower(language));
		g_shown = it == g_languages.end() ? nullptr : &it->second;
	}

	std::string Text(const std::string& english)
	{
		const auto* language = g_shown.load();
		return language ? In(*language, english, 0) : english;
	}
}
