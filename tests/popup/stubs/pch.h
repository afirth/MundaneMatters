#pragma once
// Stands in for src/PCH.h: the few game and SKSE names Confirm.cpp uses.
#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <deque>
#include <filesystem>
#include <format>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

using namespace std::literals;
using json = nlohmann::json;

namespace RE
{
	using FormID = std::uint32_t;
	struct UI
	{
		static UI* GetSingleton() { return nullptr; }
		bool GameIsPaused() { return false; }
		bool IsMenuOpen(std::string_view) { return false; }
	};
	namespace BSScript
	{
		struct Variable
		{
			bool IsBool() const { return false; }
			bool GetBool() const { return false; }
		};
	}
}

namespace SKSE
{
	struct TaskInterface
	{
		void AddTask(std::function<void()> fn);
	};
	TaskInterface* GetTaskInterface();
	namespace log
	{
		std::optional<std::filesystem::path> log_directory();
		template <class... A> void info(std::format_string<A...>, A&&...) {}
		template <class... A> void warn(std::format_string<A...>, A&&...) {}
		template <class... A> void error(std::format_string<A...>, A&&...) {}
	}
}
namespace logger = SKSE::log;
