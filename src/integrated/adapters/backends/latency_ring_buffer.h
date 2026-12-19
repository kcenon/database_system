// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, kcenon
// See the LICENSE file in the project root for full license information.

#pragma once

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace kcenon::database::integrated::adapters::backends::detail
{

struct latency_ring_view
{
	std::vector<std::chrono::microseconds>& samples;
	std::size_t capacity;
	std::size_t& head;
	std::size_t& count;
	std::int64_t& sum_us;
	std::size_t& min_count;
	std::size_t& max_count;
	bool& min_max_dirty;
	bool& percentiles_dirty;
	std::chrono::microseconds& min_latency;
	std::chrono::microseconds& max_latency;
	std::chrono::microseconds& avg_latency;
	std::chrono::microseconds& p95_latency;
	std::chrono::microseconds& p99_latency;
};

inline void record_latency_sample(latency_ring_view state, std::chrono::microseconds duration)
{
	if (state.capacity == 0) {
		return;
	}

	if (state.samples.size() < state.capacity && state.head == 0) {
		state.samples.push_back(duration);
		++state.count;
	} else if (state.count < state.samples.size()) {
		const std::size_t tail = (state.head + state.count) % state.samples.size();
		state.samples[tail] = duration;
		++state.count;
	} else {
		const auto evicted = state.samples[state.head];
		state.sum_us -= evicted.count();
		if (evicted == state.min_latency && state.min_count > 0 && --state.min_count == 0) {
			state.min_max_dirty = true;
		}
		if (evicted == state.max_latency && state.max_count > 0 && --state.max_count == 0) {
			state.min_max_dirty = true;
		}
		state.samples[state.head] = duration;
		state.head = (state.head + 1) % state.samples.size();
	}

	state.sum_us += duration.count();
	if (state.count == 1) {
		state.min_latency = duration;
		state.max_latency = duration;
		state.min_count = 1;
		state.max_count = 1;
		state.min_max_dirty = false;
	} else {
		if (duration < state.min_latency) {
			state.min_latency = duration;
			state.min_count = 1;
		} else if (duration == state.min_latency) {
			++state.min_count;
		}

		if (duration > state.max_latency) {
			state.max_latency = duration;
			state.max_count = 1;
		} else if (duration == state.max_latency) {
			++state.max_count;
		}
	}

	state.avg_latency = std::chrono::microseconds(
		state.sum_us / static_cast<std::int64_t>(state.count));
	state.percentiles_dirty = true;
}

inline void flush_latency_derived_metrics(latency_ring_view state)
{
	if (state.count == 0 || (!state.percentiles_dirty && !state.min_max_dirty)) {
		return;
	}

	std::vector<std::chrono::microseconds> scratch;
	scratch.reserve(state.count);
	const std::size_t buf_size = state.samples.size();
	const std::size_t first_chunk = std::min(state.count, buf_size - state.head);
	scratch.insert(
		scratch.end(),
		state.samples.begin() + static_cast<std::ptrdiff_t>(state.head),
		state.samples.begin() + static_cast<std::ptrdiff_t>(state.head + first_chunk));
	if (first_chunk < state.count) {
		scratch.insert(
			scratch.end(),
			state.samples.begin(),
			state.samples.begin() + static_cast<std::ptrdiff_t>(state.count - first_chunk));
	}

	if (state.min_max_dirty) {
		auto min_t = scratch[0];
		auto max_t = scratch[0];
		std::size_t min_c = 0;
		std::size_t max_c = 0;
		for (const auto& s : scratch) {
			if (s < min_t) {
				min_t = s;
				min_c = 1;
			} else if (s == min_t) {
				++min_c;
			}
			if (s > max_t) {
				max_t = s;
				max_c = 1;
			} else if (s == max_t) {
				++max_c;
			}
		}
		state.min_latency = min_t;
		state.max_latency = max_t;
		state.min_count = min_c;
		state.max_count = max_c;
		state.min_max_dirty = false;
	}

	if (state.percentiles_dirty) {
		const std::size_t p95_idx = static_cast<std::size_t>(
			0.95 * static_cast<double>(scratch.size() - 1));
		std::nth_element(
			scratch.begin(),
			scratch.begin() + static_cast<std::ptrdiff_t>(p95_idx),
			scratch.end());
		state.p95_latency = scratch[p95_idx];

		const std::size_t p99_idx = static_cast<std::size_t>(
			0.99 * static_cast<double>(scratch.size() - 1));
		std::nth_element(
			scratch.begin() + static_cast<std::ptrdiff_t>(p95_idx),
			scratch.begin() + static_cast<std::ptrdiff_t>(p99_idx),
			scratch.end());
		state.p99_latency = scratch[p99_idx];
		state.percentiles_dirty = false;
	}
}

} // namespace kcenon::database::integrated::adapters::backends::detail
