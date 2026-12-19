// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, kcenon
// See the LICENSE file in the project root for full license information.

#pragma once

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace kcenon::database::detail
{

template <typename T>
concept has_fp_from_chars = requires(const char* first, const char* last, T& val) {
	std::from_chars(first, last, val);
};

template <typename T>
concept has_fp_to_chars = requires(char* first, char* last, T val) {
	std::to_chars(first, last, val);
};

template <typename T>
concept has_fp_to_chars_precision =
	requires(char* first, char* last, T val, std::chars_format fmt, int prec) {
		std::to_chars(first, last, val, fmt, prec);
	};

inline bool fast_parse_int64(std::string_view sv, int64_t& out) noexcept
{
	if (sv.empty()) {
		return false;
	}
	auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
	return ec == std::errc() && ptr == sv.data() + sv.size();
}

inline bool fast_parse_uint64(std::string_view sv, uint64_t& out) noexcept
{
	if (sv.empty()) {
		return false;
	}
	auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
	return ec == std::errc() && ptr == sv.data() + sv.size();
}

template <typename T>
inline bool fast_parse_double_impl(std::string_view sv, T& out)
{
	if (sv.empty()) {
		return false;
	}

	if constexpr (has_fp_from_chars<T>) {
		auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
		if (ec == std::errc() && ptr == sv.data() + sv.size()) {
			return true;
		}
	}

	auto parse_cstr = [sv](const char* cstr, T& result) -> bool {
		errno = 0;
		char* end = nullptr;
		const double val = std::strtod(cstr, &end);
		if (end != cstr + sv.size()) {
			return false;
		}
		if (errno == ERANGE && (val == HUGE_VAL || val == -HUGE_VAL)) {
			return false;
		}
		result = static_cast<T>(val);
		return true;
	};

	char stack_buf[128];
	if (sv.size() < sizeof(stack_buf)) {
		std::char_traits<char>::copy(stack_buf, sv.data(), sv.size());
		stack_buf[sv.size()] = '\0';
		return parse_cstr(stack_buf, out);
	}

	std::string heap_buf(sv);
	return parse_cstr(heap_buf.c_str(), out);
}

inline bool fast_parse_double(std::string_view sv, double& out)
{
	return fast_parse_double_impl<double>(sv, out);
}

inline void append_int64(std::string& out, int64_t val)
{
	char buf[32];
	auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), val);
	if (ec == std::errc()) {
		out.append(buf, ptr);
	}
}

inline void append_uint64(std::string& out, uint64_t val)
{
	char buf[32];
	auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), val);
	if (ec == std::errc()) {
		out.append(buf, ptr);
	}
}

template <typename T>
inline void append_double_impl(std::string& out, T val, int precision = 0)
{
	char buf[64];
	if (precision > 0) {
		if constexpr (has_fp_to_chars_precision<T>) {
			auto [ptr, ec] = std::to_chars(
				buf, buf + sizeof(buf), val, std::chars_format::general, precision);
			if (ec == std::errc()) {
				out.append(buf, ptr);
				return;
			}
		}
		const int len = std::snprintf(buf, sizeof(buf), "%.*g", precision, static_cast<double>(val));
		if (len > 0 && static_cast<std::size_t>(len) < sizeof(buf)) {
			out.append(buf, static_cast<std::size_t>(len));
		}
		return;
	}

	if constexpr (has_fp_to_chars<T>) {
		auto [ptr, ec] = std::to_chars(buf, buf + sizeof(buf), val);
		if (ec == std::errc()) {
			out.append(buf, ptr);
			return;
		}
	}
	const int len = std::snprintf(buf, sizeof(buf), "%.15g", static_cast<double>(val));
	if (len > 0 && static_cast<std::size_t>(len) < sizeof(buf)) {
		out.append(buf, static_cast<std::size_t>(len));
	}
}

inline void append_double(std::string& out, double val, int precision = 0)
{
	append_double_impl<double>(out, val, precision);
}

inline void append_quoted_sql_string(std::string& out, std::string_view sv)
{
	out.reserve(out.size() + sv.size() + 4);
	out.push_back('\'');
	for (char c : sv) {
		if (c == '\'') {
			out.append("''", 2);
		} else {
			out.push_back(c);
		}
	}
	out.push_back('\'');
}

inline void append_hex_bytes(std::string& out, const std::vector<uint8_t>& data)
{
	static constexpr char kHexDigits[] = "0123456789abcdef";
	out.reserve(out.size() + data.size() * 2);
	for (uint8_t byte : data) {
		out.push_back(kHexDigits[(byte >> 4) & 0x0F]);
		out.push_back(kHexDigits[byte & 0x0F]);
	}
}

} // namespace kcenon::database::detail
