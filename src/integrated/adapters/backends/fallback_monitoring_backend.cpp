// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

#include <kcenon/database/integrated/adapters/backends/fallback_monitoring_backend.h>

#include <kcenon/database/core/result.h>
#include "integrated/adapters/backends/latency_ring_buffer.h"

#include <algorithm>
#include <sstream>

namespace
{
	// In-band database_system code (see core/result.h) so the shared
	// common::error_info::code resolves to "DatabaseSystem", not the common
	// (-1..-99) band.
	constexpr int kDatabaseErrorCode =
		static_cast<int>(kcenon::database::error_code::unknown_error);

	inline common::VoidResult make_error(const std::string& msg)
	{
		return common::VoidResult(common::error_info{ kDatabaseErrorCode, msg, "" });
	}

	template<typename T>
	common::Result<T> make_error_result(const std::string& msg)
	{
		return common::Result<T>(common::error_info{ kDatabaseErrorCode, msg, "" });
	}
}

namespace kcenon::database
{
namespace integrated
{
namespace adapters
{
namespace backends
{

fallback_monitoring_backend::fallback_monitoring_backend(const db_monitoring_config& config)
	: config_(config), initialized_(false)
{
}

fallback_monitoring_backend::~fallback_monitoring_backend()
{
	if (initialized_)
	{
		shutdown();
	}
}

common::VoidResult fallback_monitoring_backend::initialize()
{
	if (initialized_)
	{
		return common::ok();
	}

	start_time_ = std::chrono::steady_clock::now();
	initialized_ = true;
	return common::ok();
}

common::VoidResult fallback_monitoring_backend::shutdown()
{
	if (!initialized_)
	{
		return common::ok();
	}

	std::lock_guard<std::mutex> lock(mutex_);
	metrics_ = database_metrics{};
	query_latencies_.clear();
	latency_head_ = 0;
	latency_count_ = 0;
	latency_sum_us_ = 0;
	min_latency_count_ = 0;
	max_latency_count_ = 0;
	min_max_dirty_ = false;
	percentiles_dirty_ = false;
	generic_metrics_.clear();
	initialized_ = false;
	return common::ok();
}

bool fallback_monitoring_backend::is_initialized() const
{
	return initialized_;
}

common::VoidResult fallback_monitoring_backend::record_metric(const std::string& name, double value)
{
	if (!initialized_)
	{
		return make_error("Monitoring backend not initialized");
	}

	std::lock_guard<std::mutex> lock(mutex_);
	generic_metrics_[name] = value;
	return common::ok();
}

common::VoidResult fallback_monitoring_backend::record_metric(
	const std::string& name, double value,
	const std::unordered_map<std::string, std::string>& /*tags*/)
{
	// Fallback ignores tags
	return record_metric(name, value);
}

common::Result<metrics_snapshot> fallback_monitoring_backend::get_metrics()
{
	if (!initialized_)
	{
		return make_error_result<metrics_snapshot>("Monitoring backend not initialized");
	}

	std::lock_guard<std::mutex> lock(mutex_);

	metrics_snapshot snapshot;
	snapshot.source_id = "database_fallback";

	// Connection metrics
	snapshot.gauges["db.connections.active"] = static_cast<double>(metrics_.active_connections);
	snapshot.gauges["db.connections.idle"] = static_cast<double>(metrics_.idle_connections);
	snapshot.gauges["db.connections.usage_percent"] = metrics_.connection_usage_percent;

	// Query metrics
	snapshot.gauges["db.query.avg_latency_us"] = static_cast<double>(metrics_.avg_query_latency.count());
	snapshot.gauges["db.query.success_rate"] = metrics_.query_success_rate;

	snapshot.counters["db.queries.total"] = metrics_.total_queries;
	snapshot.counters["db.queries.successful"] = metrics_.successful_queries;
	snapshot.counters["db.queries.failed"] = metrics_.failed_queries;

	// Transaction metrics
	snapshot.counters["db.transactions.committed"] = metrics_.committed_transactions;
	snapshot.counters["db.transactions.rolled_back"] = metrics_.rolled_back_transactions;

	// Generic metrics
	for (const auto& [name, value] : generic_metrics_)
	{
		snapshot.gauges[name] = value;
	}

	return snapshot;
}

common::Result<health_check_result> fallback_monitoring_backend::check_health()
{
	if (!initialized_)
	{
		return make_error_result<health_check_result>("Monitoring backend not initialized");
	}

	std::lock_guard<std::mutex> lock(mutex_);

	health_check_result result;
	result.status = health_status::healthy;
	result.message = "Database system healthy";

	// Connection pool health check
	if (metrics_.connection_usage_percent > config_.connection_usage_warning_threshold * 100.0)
	{
		result.status = health_status::degraded;
		result.message = "Connection pool usage critical";
		result.metadata["connection_usage"] = std::to_string(metrics_.connection_usage_percent) + "%";
	}

	// Query latency health check
	if (metrics_.avg_query_latency > config_.query_latency_warning)
	{
		result.status = health_status::degraded;
		result.message = "Query latency critical";
		result.metadata["avg_latency_us"] = std::to_string(metrics_.avg_query_latency.count());
	}

	// Query success rate health check
	if (metrics_.total_queries > 10 && metrics_.query_success_rate < 0.95)
	{
		result.status = health_status::degraded;
		result.message = "Query success rate low";
		result.metadata["success_rate"] = std::to_string(metrics_.query_success_rate);
	}

	return result;
}

common::VoidResult fallback_monitoring_backend::reset()
{
	if (!initialized_)
	{
		return make_error("Monitoring backend not initialized");
	}

	std::lock_guard<std::mutex> lock(mutex_);
	metrics_ = database_metrics{};
	query_latencies_.clear();
	latency_head_ = 0;
	latency_count_ = 0;
	latency_sum_us_ = 0;
	min_latency_count_ = 0;
	max_latency_count_ = 0;
	min_max_dirty_ = false;
	percentiles_dirty_ = false;
	generic_metrics_.clear();
	return common::ok();
}

void fallback_monitoring_backend::record_query_execution(std::chrono::microseconds duration, bool success)
{
	std::lock_guard<std::mutex> lock(mutex_);

	metrics_.total_queries++;
	if (success)
	{
		metrics_.successful_queries++;
	}
	else
	{
		metrics_.failed_queries++;
	}

	if (metrics_.total_queries > 0)
	{
		metrics_.query_success_rate = static_cast<double>(metrics_.successful_queries) / metrics_.total_queries;
	}

	constexpr std::size_t kFallbackMaxSamples = 1000;
	detail::record_latency_sample(
		detail::latency_ring_view{
			query_latencies_,
			kFallbackMaxSamples,
			latency_head_,
			latency_count_,
			latency_sum_us_,
			min_latency_count_,
			max_latency_count_,
			min_max_dirty_,
			percentiles_dirty_,
			metrics_.min_query_latency,
			metrics_.max_query_latency,
			metrics_.avg_query_latency,
			metrics_.p95_query_latency,
			metrics_.p99_query_latency
		},
		duration);
}

void fallback_monitoring_backend::record_connection_acquired()
{
	// Handled by update_pool_stats
}

void fallback_monitoring_backend::record_connection_released()
{
	// Handled by update_pool_stats
}

void fallback_monitoring_backend::update_pool_stats(std::size_t active, std::size_t idle, std::size_t total)
{
	std::lock_guard<std::mutex> lock(mutex_);

	metrics_.active_connections = active;
	metrics_.idle_connections = idle;
	metrics_.total_connections = total;

	if (total > 0)
	{
		metrics_.connection_usage_percent = (static_cast<double>(active) / total) * 100.0;
	}
}

void fallback_monitoring_backend::record_transaction_begin()
{
	std::lock_guard<std::mutex> lock(mutex_);
	metrics_.active_transactions++;
}

void fallback_monitoring_backend::record_transaction_commit()
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (metrics_.active_transactions > 0)
	{
		metrics_.active_transactions--;
	}
	metrics_.committed_transactions++;
}

void fallback_monitoring_backend::record_transaction_rollback()
{
	std::lock_guard<std::mutex> lock(mutex_);
	if (metrics_.active_transactions > 0)
	{
		metrics_.active_transactions--;
	}
	metrics_.rolled_back_transactions++;
}

common::Result<database_metrics> fallback_monitoring_backend::get_database_metrics()
{
	if (!initialized_)
	{
		return make_error_result<database_metrics>("Monitoring backend not initialized");
	}

	std::lock_guard<std::mutex> lock(mutex_);
	update_avg_latency();
	metrics_.timestamp = std::chrono::system_clock::now();
	return metrics_;
}

std::string fallback_monitoring_backend::export_prometheus_metrics()
{
	std::lock_guard<std::mutex> lock(mutex_);

	std::ostringstream oss;
	oss << "# TYPE db_connections_active gauge\n";
	oss << "db_connections_active " << metrics_.active_connections << "\n";

	oss << "# TYPE db_connections_idle gauge\n";
	oss << "db_connections_idle " << metrics_.idle_connections << "\n";

	oss << "# TYPE db_queries_total counter\n";
	oss << "db_queries_total " << metrics_.total_queries << "\n";

	oss << "# TYPE db_queries_success_rate gauge\n";
	oss << "db_queries_success_rate " << metrics_.query_success_rate << "\n";

	oss << "# TYPE db_query_latency_avg_us gauge\n";
	oss << "db_query_latency_avg_us " << metrics_.avg_query_latency.count() << "\n";

	return oss.str();
}

std::chrono::microseconds fallback_monitoring_backend::calculate_percentile(double percentile)
{
	if (latency_count_ == 0)
	{
		return std::chrono::microseconds(0);
	}

	std::vector<std::chrono::microseconds> scratch;
	scratch.reserve(latency_count_);
	const std::size_t buf_size = query_latencies_.size();
	const std::size_t first_chunk = std::min(latency_count_, buf_size - latency_head_);
	scratch.insert(
		scratch.end(),
		query_latencies_.begin() + static_cast<std::ptrdiff_t>(latency_head_),
		query_latencies_.begin() + static_cast<std::ptrdiff_t>(latency_head_ + first_chunk));
	if (first_chunk < latency_count_)
	{
		scratch.insert(
			scratch.end(),
			query_latencies_.begin(),
			query_latencies_.begin() + static_cast<std::ptrdiff_t>(latency_count_ - first_chunk));
	}

	std::size_t idx = static_cast<std::size_t>(
		percentile * static_cast<double>(scratch.size() - 1));
	if (idx >= scratch.size())
	{
		idx = scratch.size() - 1;
	}
	std::nth_element(
		scratch.begin(),
		scratch.begin() + static_cast<std::ptrdiff_t>(idx),
		scratch.end());
	return scratch[idx];
}

void fallback_monitoring_backend::update_avg_latency()
{
	constexpr std::size_t kFallbackMaxSamples = 1000;
	detail::flush_latency_derived_metrics(detail::latency_ring_view{
		query_latencies_,
		kFallbackMaxSamples,
		latency_head_,
		latency_count_,
		latency_sum_us_,
		min_latency_count_,
		max_latency_count_,
		min_max_dirty_,
		percentiles_dirty_,
		metrics_.min_query_latency,
		metrics_.max_query_latency,
		metrics_.avg_query_latency,
		metrics_.p95_query_latency,
		metrics_.p99_query_latency
	});
}

} // namespace backends
} // namespace adapters
} // namespace integrated
} // namespace kcenon::database
