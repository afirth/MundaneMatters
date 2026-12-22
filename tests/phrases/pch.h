#pragma once
// Stands in for src/PCH.h: the few game names the word checks use.
#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <functional>
#include <iostream>
#include <mutex>
#include <optional>
#include <regex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <nlohmann/json.hpp>

using namespace std::literals;
using json = nlohmann::json;

namespace logger
{
	template <class... A>
	void info(std::format_string<A...>, A&&...)
	{}
	template <class... A>
	void error(std::format_string<A...> f, A&&... a)
	{
		std::cerr << std::format(f, std::forward<A>(a)...) << "\n";
	}
}

namespace RE
{
	using FormID = std::uint32_t;
	class Actor;
	class TESForm;
	class TESBoundObject;
	class TESObjectCELL;
	class TESObjectREFR;
	struct Calendar
	{
		static Calendar* GetSingleton()
		{
			static Calendar c;
			return &c;
		}
		std::uint32_t GetDayOfWeek() const { return 0; }
	};
}
