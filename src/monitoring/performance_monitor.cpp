// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

#include <kcenon/database/monitoring/performance_monitor.h>
#include <iostream>
#include <sstream>
#include <algorithm>
#include <iomanip>
#include <functional>

namespace
{
constexpr std::size_t kMaxQueryHistorySize = 10000;
}

namespace kcenon::database::monitoring
{
	void performance_monitor::incremental_query_stats::add(const query_metrics& m)
	{
		++total_queries;
		if (m.success) {
			++successful_queries;
		} else {
			++failed_queries;
			++error_counts[m.error_message];
		}

		total_time_us += m.execution_time.count();
		if (total_queries == 1) {
			min_time = m.execution_time;
			max_time = m.execution_time;
			min_count = 1;
			max_count = 1;
			min_max_dirty = false;
			return;
		}

		if (m.execution_time < min_time) {
			min_time = m.execution_time;
			min_count = 1;
		} else if (m.execution_time == min_time) {
			++min_count;
		}

		if (m.execution_time > max_time) {
			max_time = m.execution_time;
			max_count = 1;
		} else if (m.execution_time == max_time) {
			++max_count;
		}
	}

	void performance_monitor::incremental_query_stats::remove(const query_metrics& m)
	{
		if (total_queries == 0) {
			return;
		}
		--total_queries;
		if (m.success) {
			if (successful_queries > 0) {
				--successful_queries;
			}
		} else {
			if (failed_queries > 0) {
				--failed_queries;
			}
			auto it = error_counts.find(m.error_message);
			if (it != error_counts.end()) {
				if (--(it->second) == 0) {
					error_counts.erase(it);
				}
			}
		}

		total_time_us -= m.execution_time.count();
		if (total_queries == 0) {
			reset();
			return;
		}

		if (m.execution_time == min_time && min_count > 0) {
			if (--min_count == 0) {
				min_max_dirty = true;
			}
		}
		if (m.execution_time == max_time && max_count > 0) {
			if (--max_count == 0) {
				min_max_dirty = true;
			}
		}
	}

	void performance_monitor::incremental_query_stats::reset()
	{
		total_queries = 0;
		successful_queries = 0;
		failed_queries = 0;
		total_time_us = 0;
		min_time = std::chrono::microseconds::max();
		max_time = std::chrono::microseconds{0};
		min_count = 0;
		max_count = 0;
		min_max_dirty = false;
		error_counts.clear();
	}
	// performance_alert implementation
	performance_alert::performance_alert(alert_type type, const std::string& message,
	                                     std::chrono::steady_clock::time_point timestamp)
		: type_(type), message_(message), timestamp_(timestamp)
	{
	}

	// query_timer implementation

	// New constructor with explicit performance_monitor (Sprint 3, Task 3.2)
	query_timer::query_timer(const std::string& query, database_types db_type,
	                         std::shared_ptr<performance_monitor> monitor)
		: start_time_(std::chrono::steady_clock::now())
		, monitor_(std::move(monitor))
	{
		metrics_.query_hash = std::to_string(std::hash<std::string>{}(query));
		metrics_.start_time = start_time_;
		metrics_.db_type = db_type;
		metrics_.success = true; // Assume success unless error is set
	}


	query_timer::~query_timer()
	{
		metrics_.end_time = std::chrono::steady_clock::now();
		metrics_.execution_time = std::chrono::duration_cast<std::chrono::microseconds>(
			metrics_.end_time - metrics_.start_time);

		// Use injected monitor if available
		if (monitor_) {
			monitor_->record_query_metrics(metrics_);
		}
		// Note: If monitor is not injected, metrics are not recorded.
		// Always use query_timer with a performance_monitor instance.
	}

	void query_timer::set_error(const std::string& error)
	{
		metrics_.success = false;
		metrics_.error_message = error;
	}


	performance_monitor::performance_monitor()
	{
		// Disable background thread in sanitizer builds to avoid deadlocks
		// TSan/ASan/UBSan heavily instrument condition_variable operations causing extreme slowdowns
		// GCC defines __SANITIZE_THREAD__, __SANITIZE_ADDRESS__
		// Clang defines __has_feature(thread_sanitizer), __has_feature(address_sanitizer)

		// Check for sanitizers at compile time
		bool is_sanitizer_build = false;
#if defined(__SANITIZE_THREAD__) || defined(__SANITIZE_ADDRESS__)
		// GCC sanitizer detected
		is_sanitizer_build = true;
#endif

#ifdef __clang__
		// Clang-specific feature detection
#  if __has_feature(thread_sanitizer) || __has_feature(address_sanitizer) || __has_feature(undefined_behavior_sanitizer)
		is_sanitizer_build = true;
#  endif
#endif

		if (is_sanitizer_build) {
			// Sanitizer build detected - disable background thread.
			// Synchronize diagnostic log so concurrent construction stays TSAN-clean.
			cleanup_running_ = false;
			static std::once_flag sanitizer_log_once;
			std::call_once(sanitizer_log_once, []() {
				std::cout << "performance_monitor: background cleanup thread disabled (sanitizer build)"
				          << std::endl;
			});
		} else {
			// Normal build - start background cleanup thread
			cleanup_thread_ = std::thread(&performance_monitor::cleanup_thread, this);
		}
	}

	performance_monitor::~performance_monitor()
	{
		cleanup_running_ = false;
		cleanup_cv_.notify_all();
		if (cleanup_thread_.joinable()) {
			cleanup_thread_.join();
		}
	}

	void performance_monitor::set_alert_thresholds(double error_rate_threshold,
	                                               std::chrono::microseconds latency_threshold)
	{
		error_rate_threshold_ = error_rate_threshold;
		latency_threshold_ = latency_threshold;
	}

	void performance_monitor::record_query_metrics(const query_metrics& metrics)
	{
		if (!monitoring_enabled_) return;

		bool slow_query = false;
		bool high_error_rate = false;
		bool high_latency = false;
		double err_rate = 0.0;
		int64_t avg_us = 0;

		{
			std::lock_guard<std::mutex> lock(metrics_mutex_);

			if (history_count_ > 0 && metrics.start_time != std::chrono::steady_clock::time_point{}) {
				if (metrics.start_time < last_start_time_) {
					history_is_sorted_ = false;
				}
				last_start_time_ = metrics.start_time;

				if (retention_period_.count() > 0 && history_is_sorted_ &&
				    metrics.start_time.time_since_epoch() > retention_period_) {
					prune_expired_locked(metrics.start_time - retention_period_);
				}
			} else if (history_count_ == 0) {
				last_start_time_ = metrics.start_time;
				history_is_sorted_ = true;
			}

			// Bounded circular buffer push (O(1))
			if (query_history_.size() < kMaxQueryHistorySize && history_head_ == 0) {
				query_history_.push_back(metrics);
				++history_count_;
			} else if (history_count_ < query_history_.size()) {
				const size_t tail = (history_head_ + history_count_) % query_history_.size();
				query_history_[tail] = metrics;
				++history_count_;
			} else {
				const query_metrics& evicted = query_history_[history_head_];
				overall_stats_.remove(evicted);
				db_stats_[evicted.db_type].remove(evicted);
				query_history_[history_head_] = metrics;
				history_head_ = (history_head_ + 1) % query_history_.size();
			}

			overall_stats_.add(metrics);
			db_stats_[metrics.db_type].add(metrics);

			// Single hash lookup for pattern statistics
			auto& pattern_stat = query_pattern_stats_[metrics.query_hash];
			++pattern_stat.first;
			pattern_stat.second += metrics.execution_time.count();

			// Evaluate all alert conditions in O(1) under the same lock
			slow_query = (metrics.execution_time > latency_threshold_);
			if (overall_stats_.total_queries > 0) {
				err_rate = static_cast<double>(overall_stats_.failed_queries) /
					static_cast<double>(overall_stats_.total_queries);
				avg_us = overall_stats_.total_time_us /
					static_cast<int64_t>(overall_stats_.total_queries);
				high_error_rate = (err_rate > error_rate_threshold_);
				high_latency = (std::chrono::microseconds(avg_us) > latency_threshold_);
			}
		}

		// Emit alerts outside metrics_mutex_ to avoid deadlock
		if (slow_query) {
			emit_alert(performance_alert::alert_type::slow_query,
			          "Slow query detected: " + std::to_string(metrics.execution_time.count()) + "us");
		}
		if (high_error_rate) {
			emit_alert(performance_alert::alert_type::high_error_rate,
			          "High error rate: " + std::to_string(err_rate * 100.0) + "%");
		}
		if (high_latency) {
			emit_alert(performance_alert::alert_type::high_latency,
			          "High average latency: " + std::to_string(avg_us) + "us");
		}
	}

	void performance_monitor::record_connection_metrics(database_types db_type, const connection_metrics& metrics)
	{
		if (!monitoring_enabled_) return;

		bool pool_exhaustion = false;
		size_t active = 0;
		size_t total = 0;
		{
			std::lock_guard<std::mutex> lock(metrics_mutex_);
			auto& stored_metrics = connection_metrics_[db_type];
			stored_metrics.total_connections.store(metrics.total_connections.load());
			stored_metrics.active_connections.store(metrics.active_connections.load());
			stored_metrics.idle_connections.store(metrics.idle_connections.load());
			stored_metrics.failed_connections.store(metrics.failed_connections.load());
			stored_metrics.avg_acquisition_time.store(metrics.avg_acquisition_time.load());
			stored_metrics.max_acquisition_time.store(metrics.max_acquisition_time.load());
			stored_metrics.last_update = metrics.last_update;

			// Check for connection pool exhaustion (evaluate under lock, act outside)
			total = metrics.total_connections.load();
			active = metrics.active_connections.load();
			pool_exhaustion = (total > 0 && (double(active) / total) > 0.9);
		}

		if (pool_exhaustion) {
			emit_alert(performance_alert::alert_type::connection_pool_exhaustion,
			          "Connection pool utilization high: " + std::to_string(active) + "/" + std::to_string(total));
		}
	}

	void performance_monitor::record_slow_query(const std::string& query, std::chrono::microseconds execution_time)
	{
		if (!monitoring_enabled_) return;

		emit_alert(performance_alert::alert_type::slow_query,
		          "Slow query: " + query.substr(0, 100) + "... (" +
		          std::to_string(execution_time.count()) + "μs)");
	}

	void performance_monitor::prune_expired_locked(std::chrono::steady_clock::time_point cutoff)
	{
		if (history_count_ == 0) {
			return;
		}

		if (history_is_sorted_) {
			const size_t cap = query_history_.size();
			while (history_count_ > 0 && query_history_[history_head_].start_time < cutoff) {
				const query_metrics& front = query_history_[history_head_];
				overall_stats_.remove(front);
				db_stats_[front.db_type].remove(front);
				history_head_ = (history_head_ + 1) % cap;
				--history_count_;
			}
			if (history_count_ == 0) {
				history_head_ = 0;
			}
			return;
		}

		const size_t cap = query_history_.size();
		std::vector<query_metrics> retained;
		retained.reserve(history_count_);
		overall_stats_.reset();
		db_stats_.clear();

		for (size_t i = 0; i < history_count_; ++i) {
			const auto& entry = query_history_[(history_head_ + i) % cap];
			if (entry.start_time >= cutoff) {
				overall_stats_.add(entry);
				db_stats_[entry.db_type].add(entry);
				retained.push_back(entry);
			}
		}

		query_history_ = std::move(retained);
		history_head_ = 0;
		history_count_ = query_history_.size();
	}

	void performance_monitor::refresh_min_max_locked(
		incremental_query_stats& stats,
		database_types filter_type,
		bool filter_by_type) const
	{
		if (!stats.min_max_dirty || stats.total_queries == 0) {
			return;
		}

		std::chrono::microseconds min_t{std::chrono::microseconds::max()};
		std::chrono::microseconds max_t{0};
		size_t min_c = 0;
		size_t max_c = 0;
		const size_t cap = query_history_.size();

		for (size_t i = 0; i < history_count_; ++i) {
			const auto& m = query_history_[(history_head_ + i) % cap];
			if (filter_by_type && m.db_type != filter_type) {
				continue;
			}
			if (m.execution_time < min_t) {
				min_t = m.execution_time;
				min_c = 1;
			} else if (m.execution_time == min_t) {
				++min_c;
			}
			if (m.execution_time > max_t) {
				max_t = m.execution_time;
				max_c = 1;
			} else if (m.execution_time == max_t) {
				++max_c;
			}
		}

		stats.min_time = min_t;
		stats.max_time = max_t;
		stats.min_count = min_c;
		stats.max_count = max_c;
		stats.min_max_dirty = false;
	}

	performance_summary performance_monitor::get_performance_summary() const
	{
		std::lock_guard<std::mutex> lock(metrics_mutex_);

		const auto now = std::chrono::steady_clock::now();
		performance_summary summary;
		summary.measurement_start = now - retention_period_;
		summary.measurement_end = now;

		if (history_count_ == 0) {
			return summary;
		}

		auto* self = const_cast<performance_monitor*>(this);
		self->prune_expired_locked(summary.measurement_start);

		summary.total_queries = overall_stats_.total_queries;
		summary.successful_queries = overall_stats_.successful_queries;
		summary.failed_queries = overall_stats_.failed_queries;
		summary.error_counts = overall_stats_.error_counts;

		if (summary.total_queries > 0) {
			refresh_min_max_locked(self->overall_stats_, database_types::none, false);
			summary.avg_query_time = std::chrono::microseconds(
				overall_stats_.total_time_us / static_cast<int64_t>(summary.total_queries));
			summary.min_query_time = overall_stats_.min_time;
			summary.max_query_time = overall_stats_.max_time;
			summary.error_rate =
				static_cast<double>(summary.failed_queries) / static_cast<double>(summary.total_queries);
		}

		// Calculate QPS
		auto duration_seconds = std::chrono::duration_cast<std::chrono::seconds>(
			summary.measurement_end - summary.measurement_start).count();
		if (duration_seconds > 0) {
			summary.queries_per_second = double(summary.total_queries) / duration_seconds;
		}

		// Connection metrics summary
		size_t total_connections = 0;
		size_t active_connections = 0;
		for (const auto& [db_type, conn_metrics] : connection_metrics_) {
			total_connections += conn_metrics.total_connections.load();
			active_connections += conn_metrics.active_connections.load();
		}

		summary.total_connections = total_connections;
		summary.active_connections = active_connections;
		if (total_connections > 0) {
			summary.connection_utilization = double(active_connections) / total_connections;
		}

		return summary;
	}

	performance_summary performance_monitor::get_performance_summary(database_types db_type) const
	{
		std::lock_guard<std::mutex> lock(metrics_mutex_);

		const auto now = std::chrono::steady_clock::now();
		performance_summary summary;
		summary.measurement_start = now - retention_period_;
		summary.measurement_end = now;

		auto* self = const_cast<performance_monitor*>(this);
		self->prune_expired_locked(summary.measurement_start);

		auto db_it = db_stats_.find(db_type);
		if (db_it != db_stats_.end()) {
			const auto& stats = db_it->second;
			summary.total_queries = stats.total_queries;
			summary.successful_queries = stats.successful_queries;
			summary.failed_queries = stats.failed_queries;

			if (summary.total_queries > 0) {
				refresh_min_max_locked(self->db_stats_[db_type], db_type, true);
				summary.avg_query_time = std::chrono::microseconds(
					stats.total_time_us / static_cast<int64_t>(summary.total_queries));
				summary.min_query_time = stats.min_time;
				summary.max_query_time = stats.max_time;
				summary.error_rate =
					static_cast<double>(summary.failed_queries) / static_cast<double>(summary.total_queries);
			}
		}

		// Connection metrics for specific database
		auto it = connection_metrics_.find(db_type);
		if (it != connection_metrics_.end()) {
			summary.total_connections = it->second.total_connections.load();
			summary.active_connections = it->second.active_connections.load();
			if (summary.total_connections > 0) {
				summary.connection_utilization = double(summary.active_connections) / summary.total_connections;
			}
		}

		return summary;
	}

	std::vector<query_metrics> performance_monitor::get_recent_queries(std::chrono::minutes window) const
	{
		std::lock_guard<std::mutex> lock(metrics_mutex_);

		auto cutoff = std::chrono::steady_clock::now() - window;
		std::vector<query_metrics> recent;
		if (history_count_ == 0) {
			return recent;
		}

		const size_t cap = query_history_.size();
		for (size_t i = 0; i < history_count_; ++i) {
			const auto& m = query_history_[(history_head_ + i) % cap];
			if (m.start_time >= cutoff) {
				recent.push_back(m);
			}
		}

		return recent;
	}

	std::vector<query_metrics> performance_monitor::get_slow_queries(std::chrono::microseconds threshold) const
	{
		std::lock_guard<std::mutex> lock(metrics_mutex_);

		std::vector<query_metrics> slow_queries;
		if (history_count_ == 0) {
			return slow_queries;
		}

		const size_t cap = query_history_.size();
		for (size_t i = 0; i < history_count_; ++i) {
			const auto& m = query_history_[(history_head_ + i) % cap];
			if (m.execution_time >= threshold) {
				slow_queries.push_back(m);
			}
		}

		return slow_queries;
	}

	void performance_monitor::update_connection_count(database_types db_type, size_t active, size_t total)
	{
		if (!monitoring_enabled_) return;

		std::lock_guard<std::mutex> lock(metrics_mutex_);
		auto& metrics = connection_metrics_[db_type];
		metrics.active_connections = active;
		metrics.total_connections = total;
		metrics.last_update = std::chrono::steady_clock::now();
	}

	connection_metrics performance_monitor::get_connection_metrics(database_types db_type) const
	{
		std::lock_guard<std::mutex> lock(metrics_mutex_);
		auto it = connection_metrics_.find(db_type);
		if (it != connection_metrics_.end()) {
			connection_metrics result;
			result.total_connections.store(it->second.total_connections.load());
			result.active_connections.store(it->second.active_connections.load());
			result.idle_connections.store(it->second.idle_connections.load());
			result.failed_connections.store(it->second.failed_connections.load());
			result.avg_acquisition_time.store(it->second.avg_acquisition_time.load());
			result.max_acquisition_time.store(it->second.max_acquisition_time.load());
			result.last_update = it->second.last_update;
			return result;
		}
		return connection_metrics{};
	}

	void performance_monitor::register_alert_handler(std::function<void(const performance_alert&)> handler)
	{
		std::lock_guard<std::mutex> lock(handlers_mutex_);
		alert_handlers_.push_back(handler);
	}

	std::vector<performance_alert> performance_monitor::get_recent_alerts(std::chrono::minutes window) const
	{
		std::lock_guard<std::mutex> lock(metrics_mutex_);

		auto cutoff = std::chrono::steady_clock::now() - window;
		std::vector<performance_alert> recent;

		std::copy_if(alerts_.begin(), alerts_.end(), std::back_inserter(recent),
			[cutoff](const performance_alert& alert) {
				return alert.timestamp() >= cutoff;
			});

		return recent;
	}

	void performance_monitor::clear_metrics()
	{
		std::lock_guard<std::mutex> lock(metrics_mutex_);
		query_history_.clear();
		history_head_ = 0;
		history_count_ = 0;
		history_is_sorted_ = true;
		last_start_time_ = std::chrono::steady_clock::time_point{};
		overall_stats_.reset();
		db_stats_.clear();
		connection_metrics_.clear();
		alerts_.clear();
		query_pattern_stats_.clear();
	}

	void performance_monitor::cleanup_old_metrics()
	{
		std::lock_guard<std::mutex> lock(metrics_mutex_);

		auto cutoff = std::chrono::steady_clock::now() - retention_period_;
		prune_expired_locked(cutoff);

		// Remove old alerts
		alerts_.erase(
			std::remove_if(alerts_.begin(), alerts_.end(),
				[cutoff](const performance_alert& alert) {
					return alert.timestamp() < cutoff;
				}),
			alerts_.end());
	}

	std::string performance_monitor::get_metrics_json() const
	{
		auto summary = get_performance_summary();

		std::ostringstream json;
		json << "{\n";
		json << "  \"total_queries\": " << summary.total_queries << ",\n";
		json << "  \"successful_queries\": " << summary.successful_queries << ",\n";
		json << "  \"failed_queries\": " << summary.failed_queries << ",\n";
		json << "  \"avg_query_time_us\": " << summary.avg_query_time.count() << ",\n";
		json << "  \"queries_per_second\": " << summary.queries_per_second << ",\n";
		json << "  \"error_rate\": " << summary.error_rate << ",\n";
		json << "  \"total_connections\": " << summary.total_connections << ",\n";
		json << "  \"active_connections\": " << summary.active_connections << ",\n";
		json << "  \"connection_utilization\": " << summary.connection_utilization << "\n";
		json << "}";

		return json.str();
	}

	void performance_monitor::cleanup_thread()
	{
		// Cleanup every 5 minutes, but check shutdown flag every second
		const auto cleanup_interval = std::chrono::minutes(5);
		auto last_cleanup = std::chrono::steady_clock::now();

		while (cleanup_running_) {
			std::unique_lock<std::mutex> lock(cleanup_mutex_);
			// Wait for 1 second or until notified to stop
			cleanup_cv_.wait_for(lock, std::chrono::seconds(1), [this] { return !cleanup_running_.load(); });

			// Perform cleanup every 5 minutes
			auto now = std::chrono::steady_clock::now();
			if (cleanup_running_ && (now - last_cleanup) >= cleanup_interval) {
				cleanup_old_metrics();
				check_thresholds();
				last_cleanup = now;
			}
		}
	}

	void performance_monitor::check_thresholds()
	{
		bool high_error_rate = false;
		bool high_latency = false;
		double err_rate = 0.0;
		int64_t avg_us = 0;

		{
			std::lock_guard<std::mutex> lock(metrics_mutex_);
			if (overall_stats_.total_queries == 0) {
				return;
			}
			err_rate = static_cast<double>(overall_stats_.failed_queries) /
				static_cast<double>(overall_stats_.total_queries);
			avg_us = overall_stats_.total_time_us /
				static_cast<int64_t>(overall_stats_.total_queries);
			high_error_rate = (err_rate > error_rate_threshold_);
			high_latency = (std::chrono::microseconds(avg_us) > latency_threshold_);
		}

		if (high_error_rate) {
			emit_alert(performance_alert::alert_type::high_error_rate,
			          "High error rate: " + std::to_string(err_rate * 100.0) + "%");
		}

		if (high_latency) {
			emit_alert(performance_alert::alert_type::high_latency,
			          "High average latency: " + std::to_string(avg_us) + "us");
		}
	}

	void performance_monitor::emit_alert(performance_alert::alert_type type, const std::string& message)
	{
		performance_alert alert(type, message, std::chrono::steady_clock::now());

		{
			std::lock_guard<std::mutex> lock(metrics_mutex_);
			alerts_.push_back(alert);
		}

		// Notify alert handlers
		std::lock_guard<std::mutex> lock(handlers_mutex_);
		for (const auto& handler : alert_handlers_) {
			try {
				handler(alert);
			} catch (const std::exception& e) {
				std::cerr << "Alert handler exception: " << e.what() << std::endl;
			}
		}
	}

	std::string performance_monitor::calculate_query_hash(const std::string& query) const
	{
		return std::to_string(std::hash<std::string>{}(query));
	}

	// prometheus_exporter implementation
	prometheus_exporter::prometheus_exporter(const std::string& endpoint, int port)
		: endpoint_(endpoint), port_(port)
	{
	}

	bool prometheus_exporter::export_metrics(const performance_summary& summary)
	{
		// In a real implementation, this would send HTTP POST to Prometheus push gateway
		std::string metrics = format_prometheus_metrics(summary);
		std::cout << "Prometheus metrics:\n" << metrics << std::endl;
		return true;
	}

	bool prometheus_exporter::export_alerts(const std::vector<performance_alert>& alerts)
	{
		// Export alerts as metrics
		for (const auto& alert : alerts) {
			std::cout << "database_alert{type=\"" << static_cast<int>(alert.type())
			          << "\"} 1 " << std::chrono::duration_cast<std::chrono::milliseconds>(
			              alert.timestamp().time_since_epoch()).count() << std::endl;
		}
		return true;
	}

	std::string prometheus_exporter::format_prometheus_metrics(const performance_summary& summary) const
	{
		std::ostringstream metrics;

		metrics << "# HELP database_queries_total Total number of database queries\n";
		metrics << "# TYPE database_queries_total counter\n";
		metrics << "database_queries_total " << summary.total_queries << "\n";

		metrics << "# HELP database_query_duration_microseconds Average query duration in microseconds\n";
		metrics << "# TYPE database_query_duration_microseconds gauge\n";
		metrics << "database_query_duration_microseconds " << summary.avg_query_time.count() << "\n";

		metrics << "# HELP database_error_rate Query error rate\n";
		metrics << "# TYPE database_error_rate gauge\n";
		metrics << "database_error_rate " << summary.error_rate << "\n";

		metrics << "# HELP database_connections_active Active database connections\n";
		metrics << "# TYPE database_connections_active gauge\n";
		metrics << "database_connections_active " << summary.active_connections << "\n";

		return metrics.str();
	}

} // namespace kcenon::database::monitoring