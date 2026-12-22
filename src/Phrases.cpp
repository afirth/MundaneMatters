#include "Phrases.h"

#include "Shown.h"

#include <fstream>
#include <sstream>

namespace MundaneMatters::Phrases
{
	namespace
	{
		constexpr std::size_t kGapWords = 5;  // "_" in a phrase stands for up to this many words

		struct Part
		{
			enum Kind
			{
				kWord,   // this word
				kStem,   // "bring*": a word starting like this
				kGap     // "_": one to kGapWords words, kept (and put into English themselves)
			} kind = kWord;
			std::string text;
		};

		struct Phrase
		{
			std::vector<Part> parts;
			std::string english;  // "_" where the gap's words go
			bool alone = false;   // "^bis morgen": only when it is all that is said in its clause
			int rank = 0;         // the better match wins: more words, then exact ones, then longer
		};

		struct Number
		{
			double value = 0;
			bool times = false;  // "hundert": multiplies what stands before it
		};

		struct Language
		{
			std::string name;
			std::unordered_map<std::string, std::string> same;  // other forms of a word -> the form phrases are kept in
			std::unordered_set<std::string> skip;               // little words a phrase may have in between
			std::unordered_set<std::string> shared;             // also English words: only read as this language next to clear ones
			std::unordered_map<std::string, std::vector<Phrase>> byWord;  // by first word
			std::vector<Phrase> byStem;                                   // starting with a "stem*"
			std::unordered_set<std::string> words;  // every word used in a phrase
			std::vector<std::string> stems;         // and every "stem*"
			std::vector<std::string> endings;       // what a noun's other forms end in ("en", "er"), longest first
			std::unordered_set<std::string> compounds;  // nouns that other names end in ("suppe": "gemuesesuppe")
			std::map<std::string, Number, std::greater<>> numbers;  // the parts number words are made of
			std::string numberAnd;                                  // "und" in "fuenfunddreissig"
			std::unordered_set<std::string> negations;  // "nicht", "kein": turn the promise around wherever they stand
			std::unordered_set<std::string> affirms;    // phrases (their English) with one in it that say yes: "no problem"
			std::unordered_set<std::string> instead;    // "sondern": what stood before it wasn't a no
			std::unordered_set<std::string> breaks;     // "und", "aber": what comes next is said on its own
			std::vector<std::pair<std::string, std::string>> negated;  // "i'll" -> "i won't", longest first
			std::vector<std::pair<std::string, std::string>> asked;    // "i'll" -> "will i", in a question
		};

		std::vector<Language> g_languages;
		std::unordered_map<std::string, std::string> g_letters;  // "ä" -> "ae", from all languages

		// One character: its bytes and its number. A byte that isn't UTF-8 stands for itself (Windows-1252).
		std::pair<std::size_t, char32_t> Next(std::string_view s, std::size_t at)
		{
			const auto c = static_cast<unsigned char>(s[at]);
			const std::size_t n = c < 0x80 ? 1 : c >= 0xC2 && c < 0xE0 ? 2 : c >= 0xE0 && c < 0xF0 ? 3 : c >= 0xF0 && c < 0xF5 ? 4 : 0;
			if (n == 1) {
				return { 1, c };
			}
			if (n == 0 || at + n > s.size()) {
				return { 0, c };
			}
			char32_t code = c & (0xFF >> (n + 1));
			for (std::size_t i = 1; i < n; ++i) {
				const auto d = static_cast<unsigned char>(s[at + i]);
				if ((d & 0xC0) != 0x80) {
					return { 0, c };
				}
				code = (code << 6) | (d & 0x3F);
			}
			return { n, code };
		}

		bool IsLetter(char32_t c)
		{
			if (c < 0x80) {
				return std::isalnum(static_cast<int>(c)) != 0;
			}
			// Not punctuation: no-break space, «», “”, —, …
			return c >= 0xC0 && !(c >= 0x2000 && c <= 0x206F) && c != 0xD7 && c != 0xF7 && !(c >= 0x3000 && c <= 0x303F);
		}

		bool IsApostrophe(char32_t c)
		{
			return c == '\'' || c == 0x2019;
		}

		struct Token
		{
			std::size_t begin = 0, end = 0;  // in the line
			std::string word;                // folded, no apostrophes ("geht's" -> "gehts")
			bool letters = false;            // written with a language's own letters
		};

		std::vector<Token> Split(const std::string& line, bool joinApostrophes = true)
		{
			std::vector<Token> out;
			std::optional<Token> cur;
			for (std::size_t at = 0; at < line.size();) {
				const auto [n, c] = Next(line, at);
				const auto size = (std::max)(n, std::size_t{ 1 });
				const bool letter = IsLetter(c);
				// An apostrophe only inside a word.
				const bool inside = joinApostrophes && cur && IsApostrophe(c) && at + size < line.size() && IsLetter(Next(line, at + size).second);
				if (letter || inside) {
					if (!cur) {
						cur = Token{ at };
					}
					cur->end = at + size;
					if (letter) {
						if (c < 0x80) {
							cur->word += static_cast<char>(std::tolower(static_cast<int>(c)));
						} else {
							const auto raw = line.substr(at, size);
							const auto it = g_letters.find(raw);
							cur->word += it != g_letters.end() ? it->second : raw;
							cur->letters = cur->letters || it != g_letters.end();
						}
					}
				} else if (cur) {
					out.push_back(std::move(*cur));
					cur.reset();
				}
				at += size;
			}
			if (cur) {
				out.push_back(std::move(*cur));
			}
			return out;
		}

		const std::string& Form(const Language& l, const std::string& word)
		{
			const auto it = l.same.find(word);
			return it != l.same.end() ? it->second : word;
		}

		constexpr double kArticle = 1.0;  // "ein": a number only before "hundert"

		struct NumberParts
		{
			double total = 0, current = 0;
			int parts = 0;
			double last = 0;

			// "zwei" 2; then "hundert" 200; then "fuenf" 205, "dreissig" 235; "tausend" times all that.
			void Take(const Number& number)
			{
				const auto v = number.value;
				if (number.times && v >= 1000) {
					total += (current == 0 ? 1 : current) * v;
					current = 0;
				} else if (number.times) {
					current = (current == 0 ? 1 : current) * v;
				} else {
					current += v;
				}
				last = v;
				++parts;
			}
			double Value() const { return total + current; }
		};

		// "fuenfunddreissig", "zweihundert": the whole word made of number parts, or nothing taken.
		bool TakeNumber(const Language& l, std::string_view word, NumberParts& into)
		{
			auto n = into;
			while (!word.empty()) {
				const auto it = std::ranges::find_if(l.numbers, [&](const auto& p) { return word.starts_with(p.first); });
				if (it != l.numbers.end()) {
					n.Take(it->second);
					word.remove_prefix(it->first.size());
				} else if (n.parts > into.parts && !l.numberAnd.empty() && word.starts_with(l.numberAnd) && word.size() > l.numberAnd.size()) {
					word.remove_prefix(l.numberAnd.size());
				} else {
					return false;
				}
			}
			into = n;
			return true;
		}

		std::string Digits(double v)
		{
			return std::to_string(static_cast<long long>((std::min)(v, 999999999.0)));
		}

		// ---- reading one line ----

		class Reader
		{
		public:
			Reader(const Language& language, const std::string& line) :
				lang(language), text(line), tokens(Split(line))
			{
				for (auto& t : tokens) {
					// "I'm" is not "im".
					const bool contraction = lang.shared.contains(t.word) && t.end - t.begin != t.word.size();
					forms.push_back(contraction ? "" : Form(lang, t.word));
				}
				for (std::size_t i = 0; i < tokens.size(); ++i) {
					clear.push_back(!forms[i].empty() && !lang.shared.contains(tokens[i].word) && (tokens[i].letters || Known(i)));
					known = known || (clear.back() && Known(i));
				}
				// What is said on its own: up to a comma, a stop or an "und".
				for (std::size_t i = 0; i < tokens.size(); ++i) {
					const bool cut = i > 0 && (lang.breaks.contains(tokens[i].word) || Between(i).find_first_of(",.!?;:*()\n\"") != std::string_view::npos);
					clause.push_back(i == 0 ? 0 : clause.back() + (cut ? 1 : 0));
				}
				negated.resize(tokens.empty() ? 0 : clause.back() + 1);
				questions.resize(negated.size());
				for (std::size_t i = 0; i < tokens.size(); ++i) {
					const auto stop = text.find_first_of(",.!?;:*()\n\"", tokens[i].end);
					const bool last = i + 1 == tokens.size() || clause[i + 1] != clause[i];
					questions[clause[i]] = last && stop != std::string::npos && text[stop] == '?' && (i + 1 == tokens.size() || stop < tokens[i + 1].begin);
				}
			}

			std::string Run()
			{
				if (!known) {
					return text;  // nothing of this language in it
				}
				Range(0, tokens.size());  // finds the "nicht"
				for (std::size_t i = 1; i < tokens.size(); ++i) {
					if (clause[i] != clause[i - 1] && lang.instead.contains(tokens[i].word) && !lang.negations.contains(forms[i - 1])) {
						negated[clause[i - 1]] = false;  // "not fifty but a hundred", not "I won't, but ..."
					}
				}
				settled = true;
				std::string out = text.substr(0, tokens.front().begin);
				out += Range(0, tokens.size());
				out += text.substr(tokens.back().end);
				return out;
			}

		private:
			struct Hit
			{
				const Phrase* phrase = nullptr;
				std::size_t end = 0;                      // the token after it
				std::size_t gapFrom = 0, gapTo = 0;
			};

			bool Known(std::size_t i) const
			{
				NumberParts n;
				return lang.words.contains(forms[i]) || lang.skip.contains(tokens[i].word) || TakeNumber(lang, tokens[i].word, n) ||
				       std::ranges::any_of(lang.stems, [&](const std::string& s) { return forms[i].starts_with(s); });
			}

			std::string_view Between(std::size_t i) const
			{
				return std::string_view(text).substr(tokens[i - 1].end, tokens[i].begin - tokens[i - 1].end);
			}

			// Nothing but blanks and commas between this word and the one before.
			bool Joined(std::size_t i) const
			{
				return Between(i).find_first_of(".!?;:*()\n\"") == std::string_view::npos;
			}

			// An amount from here on, in digits, and how many words it takes: "zwei hundert", "1.500", "drei Dutzend".
			// A lone "ein" is no amount.
			std::pair<std::string, std::size_t> Amount(std::size_t at, std::size_t to) const
			{
				auto digits = [&](std::size_t i) { return !tokens[i].word.empty() && std::ranges::all_of(tokens[i].word, [](unsigned char c) { return std::isdigit(c); }); };
				if (digits(at)) {
					std::string all = tokens[at].word;
					auto next = at + 1;
					while (all.size() <= 9 && next < to && digits(next) && tokens[next].word.size() == 3 && Between(next) == "." && tokens[at].word.size() <= 3) {
						all += tokens[next++].word;
					}
					NumberParts n;
					n.Take({ all.size() <= 9 ? std::stod(all) : 0 });
					const bool times = next < to && Between(next) == " " && Times(next, n);
					return times ? std::pair{ Digits(n.Value()), next + 1 - at } : next > at + 1 ? std::pair{ all, next - at } : std::pair{ std::string(), std::size_t{ 0 } };
				}
				NumberParts n;
				const auto one = lang.numbers.find(forms[at]);
				const bool article = one != lang.numbers.end() && one->second.value == 1;
				if (article) {
					n.Take({ kArticle });
				} else if (!Times(at, n) && !TakeNumber(lang, tokens[at].word, n)) {
					return { "", 0 };
				}
				auto next = at + 1;
				for (; next < to && Between(next) == " "; ++next) {
					if (Times(next, n)) {
						continue;
					}
					// "hundert zwanzig", "hundert und zehn", but not "zwei drei".
					const bool also = tokens[next].word == lang.numberAnd && next + 1 < to && Between(next + 1) == " ";
					NumberParts more;
					if (n.last < 100 || !TakeNumber(lang, tokens[next + (also ? 1 : 0)].word, more) || more.Value() >= n.last) {
						break;
					}
					n.Take({ more.Value() });
					next += also ? 1 : 0;
				}
				if ((article && next == at + 1) || (!clear[at] && next == at + 1 && !Beside(at))) {
					return { "", 0 };
				}
				return { Digits(n.Value()), next - at };
			}

			// "hundert", "tausend", "dutzend" on its own: multiplies what came before.
			bool Times(std::size_t i, NumberParts& n) const
			{
				const auto it = lang.numbers.find(tokens[i].word);
				if (it == lang.numbers.end() || !it->second.times) {
					return false;
				}
				n.Take(it->second);
				return true;
			}

			bool HasNegation(const Phrase& p) const
			{
				return std::ranges::any_of(p.parts, [&](const Part& w) { return w.kind == Part::kWord && lang.negations.contains(w.text); });
			}

			// "i'll bring you mead" + "nicht" -> "i won't bring you mead"; "i'll bring" + "?" -> "will i bring".
			std::string Turned(std::string english, std::size_t at) const
			{
				const auto& how = questions[clause[at]] ? lang.asked : lang.negated;
				if (!questions[clause[at]] && !negated[clause[at]]) {
					return english;
				}
				for (auto& [from, to] : how) {
					if (english.starts_with(from) && (english.size() == from.size() || english[from.size()] == ' ')) {
						return to + english.substr(from.size());
					}
				}
				return english;
			}

			bool Match(const Phrase& p, std::size_t part, std::size_t at, std::size_t to, bool& sure, Hit& hit) const
			{
				if (part == p.parts.size()) {
					hit.phrase = &p;
					hit.end = at;
					return true;
				}
				const auto& want = p.parts[part];
				if (want.kind == Part::kGap) {
					for (std::size_t n = 1; n <= kGapWords && at + n <= to && Joined(at + n - 1); ++n) {
						if (Match(p, part + 1, at + n, to, sure, hit)) {
							hit.gapFrom = at;
							hit.gapTo = at + n;
							return true;
						}
					}
					return false;
				}
				if (at >= to || (part > 0 && !Joined(at))) {
					return false;
				}
				if (want.kind == Part::kWord ? forms[at] == want.text : forms[at].starts_with(want.text)) {
					const bool was = sure;
					sure = sure || clear[at];
					if (Match(p, part + 1, at + 1, to, sure, hit)) {
						return true;
					}
					sure = was;
				}
				// "warte doch mal hier": the little words don't get in the way.
				return part > 0 && lang.skip.contains(tokens[at].word) && Match(p, part, at + 1, to, sure, hit);
			}

			// A word that could be English counts as this language only beside one that can't.
			bool Beside(std::size_t at) const
			{
				for (std::size_t i = at > 2 ? at - 2 : 0; i < tokens.size() && i <= at + 2; ++i) {
					if (i != at && clear[i]) {
						return true;
					}
				}
				return false;
			}

			bool WholeClause(std::size_t from, std::size_t to) const
			{
				return (from == 0 || clause[from - 1] != clause[from]) && (to == tokens.size() || clause[to] != clause[to - 1]);
			}

			Hit Best(std::size_t at, std::size_t to) const
			{
				Hit best;
				auto consider = [&](const Phrase& p) {
					Hit hit;
					bool sure = false;
					if ((!best.phrase || p.rank > best.phrase->rank) && Match(p, 0, at, to, sure, hit) && (sure || Beside(at)) && (!p.alone || WholeClause(at, hit.end))) {
						best = hit;
					}
				};
				if (const auto it = lang.byWord.find(forms[at]); it != lang.byWord.end()) {
					std::ranges::for_each(it->second, consider);
				}
				for (auto& p : lang.byStem) {
					if (forms[at].starts_with(p.parts.front().text)) {
						consider(p);
					}
				}
				return best;
			}

			// What stood between two words, when words between them fell away: one blank, not three.
			static std::string Tidy(const std::string& between, bool keepBlank)
			{
				std::string out;
				for (char c : between) {
					if (c != ' ' || (keepBlank ? out.empty() || out.back() != ' ' : !out.empty() && out.back() != ' ')) {
						out += c;
					}
				}
				return out;
			}

			std::string Range(std::size_t from, std::size_t to)
			{
				std::string out, between;
				for (std::size_t at = from; at < to;) {
					if (at > from) {
						between += text.substr(tokens[at - 1].end, tokens[at].begin - tokens[at - 1].end);
					}
					std::string put;
					auto next = at + 1;
					const auto hit = Best(at, to);
					if (const auto [amount, words] = Amount(at, to); words > 0 && (!hit.phrase || hit.end <= at + words)) {
						next = at + words;
						put = amount;
					} else if (hit.phrase) {
						next = hit.end;
						const bool own = HasNegation(*hit.phrase);
						if (!settled && own && !lang.affirms.contains(hit.phrase->english)) {
							negated[clause[at]] = true;
						}
						// A phrase with the "nicht" in it says what it means already.
						put = own ? hit.phrase->english : Turned(hit.phrase->english, at);
						if (const auto gap = put.find('_'); gap != std::string::npos) {
							put.replace(gap, 1, Range(hit.gapFrom, hit.gapTo));
						}
					} else if (!lang.skip.contains(tokens[at].word) || !(clear[at] || Beside(at))) {
						put = tokens[at].letters ? tokens[at].word : text.substr(tokens[at].begin, tokens[at].end - tokens[at].begin);
					}
					if (!put.empty()) {
						out += Tidy(between, !out.empty()) + put;
						between.clear();
					}
					at = next;
				}
				return out + (between.find_first_not_of(' ') == std::string::npos ? "" : Tidy(between, false));
			}

			const Language& lang;
			const std::string& text;
			std::vector<Token> tokens;
			std::vector<std::string> forms;
			std::vector<bool> clear;
			std::vector<std::size_t> clause;  // which one each word is in
			std::vector<bool> negated;        // by clause: a "nicht" of its own in it
			std::vector<bool> questions;      // by clause: ends in "?"
			bool known = false;
			bool settled = false;  // the "nicht" are found
		};
	}

	std::string Utf8(std::string_view text)
	{
		// What Windows-1252 has between 0x80 and 0x9F: quotes and dashes; the rest is as in Unicode.
		static constexpr std::array<std::string_view, 32> kHigh{ "\xE2\x82\xAC", "", "\xE2\x80\x9A", "\xC6\x92", "\xE2\x80\x9E", "\xE2\x80\xA6", "\xE2\x80\xA0",
			"\xE2\x80\xA1", "\xCB\x86", "\xE2\x80\xB0", "\xC5\xA0", "\xE2\x80\xB9", "\xC5\x92", "", "\xC5\xBD", "", "", "\xE2\x80\x98", "\xE2\x80\x99",
			"\xE2\x80\x9C", "\xE2\x80\x9D", "\xE2\x80\xA2", "\xE2\x80\x93", "\xE2\x80\x94", "\xCB\x9C", "\xE2\x84\xA2", "\xC5\xA1", "\xE2\x80\xBA", "\xC5\x93", "",
			"\xC5\xBE", "\xC5\xB8" };
		std::string out;
		for (std::size_t at = 0; at < text.size();) {
			const auto [n, c] = Next(text, at);
			if (n > 0) {
				out.append(text.substr(at, n));
				at += n;
				continue;
			}
			if (c < 0xA0) {
				out += kHigh[c - 0x80];
			} else {
				out += static_cast<char>(0xC0 | (c >> 6));
				out += static_cast<char>(0x80 | (c & 0x3F));
			}
			++at;
		}
		return out;
	}

	std::string Fold(std::string_view text)
	{
		const auto s = Utf8(text);
		std::string out;
		for (std::size_t at = 0; at < s.size();) {
			const auto n = (std::max)(Next(s, at).first, std::size_t{ 1 });
			if (n == 1) {
				out += static_cast<char>(std::tolower(static_cast<unsigned char>(s[at])));
			} else {
				const auto it = g_letters.find(s.substr(at, n));
				out += it != g_letters.end() ? it->second : s.substr(at, n);
			}
			at += n;
		}
		return out;
	}

	bool SameNoun(const std::string& said, const std::string& name)
	{
		for (auto& l : g_languages) {
			// "suppe" in "gemuesesuppe"; not "wein" in "schwein", so what comes before must be a word's length.
			if (name.size() >= said.size() + 4 && name.ends_with(said) && l.compounds.contains(said)) {
				return true;
			}
			// "aepfel" / "apfel", "brote" / "brot"
			auto stem = [&](std::string w) {
				for (const std::string_view two : { "ae", "oe", "ue" }) {
					for (std::size_t at; (at = w.find(two)) != std::string::npos;) {
						w.erase(at + 1, 1);
					}
				}
				for (auto& e : l.endings) {
					if (w.size() >= e.size() + 4 && w.ends_with(e)) {
						w.resize(w.size() - e.size());
						break;
					}
				}
				return w;
			};
			const auto known = [&](const std::string& w) { return l.words.contains(Form(l, w)); };
			if ((known(said) || known(name)) && (Form(l, said) == Form(l, name) || stem(said) == stem(name))) {
				return true;
			}
		}
		return false;
	}

	std::string English(const std::string& line)
	{
		auto out = Utf8(line);
		for (auto& l : g_languages) {
			out = Reader(l, out).Run();
		}
		return out;
	}

	std::string Name(const char* name)
	{
		auto s = English(name ? name : "");
		std::ranges::transform(s, s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
		return s;
	}

	std::vector<std::string> Words(std::string_view text)
	{
		std::vector<std::string> out;
		for (auto& t : Split(Utf8(text), false)) {
			out.push_back(std::move(t.word));
		}
		return out;
	}

	void Add(const std::string& fileText)
	{
		const auto j = json::parse(fileText);
		Language l;
		l.name = j.at("language").get<std::string>();
		auto letters = g_letters;
		if (j.contains("letters")) {
			for (auto& [from, to] : j.at("letters").items()) {
				letters[from] = to.get<std::string>();
			}
		}
		std::swap(g_letters, letters);  // Fold and Split read them; put back if the rest is broken
		try {
			auto words = [&](const char* key, std::unordered_set<std::string>& into, const json& from) {
				if (from.contains(key)) {
					for (auto& w : from.at(key)) {
						into.insert(Fold(w.get<std::string>()));
					}
				}
			};
			words("skip", l.skip, j);
			words("shared", l.shared, j);
			if (j.contains("same")) {
				for (auto& [form, others] : j.at("same").items()) {
					for (auto& w : others) {
						l.same[Fold(w.get<std::string>())] = Fold(form);
					}
				}
			}
			if (j.contains("endings")) {
				l.endings = j.at("endings").get<std::vector<std::string>>();
			}
			words("compounds", l.compounds, j);
			if (j.contains("numbers")) {
				l.numberAnd = Fold(j.at("numbers").value("and", ""));
				for (auto [key, times] : { std::pair{ "parts", false }, std::pair{ "times", true } }) {
					for (auto& [word, value] : j.at("numbers").at(key).items()) {
						l.numbers[Fold(word)] = { value.get<double>(), times };
					}
				}
			}
			if (j.contains("negation")) {
				const auto& n = j.at("negation");
				for (auto& w : n.at("words")) {
					l.negations.insert(Form(l, Fold(w.get<std::string>())));
				}
				for (auto& w : n.at("breaks")) {
					l.breaks.insert(Fold(w.get<std::string>()));
				}
				words("affirms", l.affirms, n);
				words("instead", l.instead, n);
				for (auto [key, into] : { std::pair{ "becomes", &l.negated }, std::pair{ "asked", &l.asked } }) {
					for (auto& [from, to] : n.at(key).items()) {
						into->emplace_back(from, to.get<std::string>());
					}
					std::ranges::stable_sort(*into, [](const auto& a, const auto& b) { return a.first.size() > b.first.size(); });
				}
			}
			// In groups, only to keep the file readable.
			std::vector<std::pair<std::string, json>> phrases;
			for (auto& [group, list] : j.at("phrases").items()) {
				for (auto& [said, english] : list.items()) {
					phrases.emplace_back(said, english);
				}
			}
			for (auto& [said, english] : phrases) {
				Phrase p;
				p.english = english.get<std::string>();
				int gaps = 0;
				p.alone = said.starts_with('^');
				p.rank = p.alone ? 1 : 0;  // before the same words anywhere
				std::istringstream in(Fold(p.alone ? said.substr(1) : said));
				for (std::string w; in >> w;) {
					if (w == "_") {
						p.parts.push_back({ Part::kGap, "" });
						p.rank -= 10;  // the same words without one win
						++gaps;
						continue;
					}
					const bool stem = w.size() > 1 && w.ends_with('*');
					if (stem) {
						w.pop_back();
						l.stems.push_back(w);
					} else {
						w = Form(l, w);
						l.words.insert(w);
					}
					p.rank += 100 + (stem ? 0 : 20) + static_cast<int>((std::min)(w.size(), std::size_t{ 19 }));
					p.parts.push_back({ stem ? Part::kStem : Part::kWord, w });
				}
				const auto slots = std::ranges::count(p.english, '_');
				if (p.parts.empty() || p.parts.front().kind == Part::kGap || p.parts.back().kind == Part::kGap || gaps > 1 || slots != gaps) {
					throw std::runtime_error("bad phrase: \"" + said + "\"");
				}
				if (p.parts.front().kind == Part::kStem) {
					l.byStem.push_back(std::move(p));
				} else {
					auto& list = l.byWord[p.parts.front().text];
					list.push_back(std::move(p));
				}
			}
			if (j.contains("shown")) {
				Shown::Add(l.name, j.at("shown").get<std::map<std::string, std::string>>());
			}
		} catch (...) {
			std::swap(g_letters, letters);
			throw;
		}
		g_languages.push_back(std::move(l));
	}

	int Load(const std::filesystem::path& folder)
	{
		g_languages.clear();
		g_letters.clear();
		std::vector<std::filesystem::path> files;
		std::error_code ec;
		for (std::filesystem::directory_iterator it(folder, ec), end; !ec && it != end; it.increment(ec)) {
			if (it->path().extension() == ".json") {
				files.push_back(it->path());
			}
		}
		std::ranges::sort(files);
		for (auto& file : files) {
			// A broken file leaves its language out; the rest of the plugin runs on.
			try {
				std::ifstream in(file, std::ios::binary);
				std::ostringstream text;
				text << in.rdbuf();
				Add(text.str());
				logger::info("language: {} ({} words)", g_languages.back().name, g_languages.back().words.size());
			} catch (const std::exception& e) {
				logger::error("language file {} not used: {}", file.filename().string(), e.what());
			}
		}
		return static_cast<int>(g_languages.size());
	}
}
