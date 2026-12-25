// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

/**
 * @file unified_database_system.cpp
 * @brief Implementation of unified database system (Phase 6)
 */

#include <kcenon/database/integrated/unified_database_system.h>
#include <kcenon/database/integrated/core/database_coordinator.h>
#include <kcenon/database/integrated/adapters/logger_adapter.h>
#include <kcenon/database/integrated/adapters/monitoring_adapter.h>
#include <kcenon/database/integrated/adapters/thread_adapter.h>
#include <kcenon/database/core/connection_pool.h>
#include <kcenon/database/core/database_backend.h>
#include <kcenon/database/core/backend_registry.h>
#include <kcenon/database/postgres_manager.h>

#include <atomic>
#include <mutex>
#include <chrono>
#include <algorithm>
#include <cctype>
#include <stdexcept>
#include <sstream>

namespace kcenon::database::integrated {

// ============================================================================
// Helper Functions
// ============================================================================

namespace {

// Default error code for these helpers: an in-band database_system value so the
// shared common::error_info::code resolves to the "DatabaseSystem" category
// rather than the common (-1..-99) band. See core/result.h for the band design.
constexpr int kDefaultErrorCode = static_cast<int>(error_code::unknown_error);

// Helper to create error VoidResult
inline kcenon::common::VoidResult make_error(const std::string& msg, int code = kDefaultErrorCode, const std::string& context = "")
{
    return kcenon::common::VoidResult(kcenon::common::error_info{code, msg, context});
}

// Helper to create error Result<T>
template <typename T>
inline kcenon::common::Result<T> make_error_result(const std::string& msg, int code = kDefaultErrorCode, const std::string& context = "")
{
    return kcenon::common::Result<T>(kcenon::common::error_info{code, msg, context});
}

} // anonymous namespace


/**
 * @brief Convert backend_type to registry name string
 */
static std::string backend_type_to_name(backend_type type) {
    switch (type) {
        case backend_type::postgres: return "postgresql";
        case backend_type::sqlite:   return "sqlite";
        case backend_type::mongodb:  return "mongodb";
        case backend_type::redis:    return "redis";
        default:                     return "";
    }
}

/**
 * @brief Create database backend instance
 *
 * First tries hardcoded backends, then falls back to backend_registry
 * for dynamically registered backends (including test stubs).
 */
static std::unique_ptr<core::database_backend> create_backend(backend_type type) {
    switch (type) {
        case backend_type::postgres:
            return std::make_unique<postgres_manager>();
        default: {
            // Fall back to backend_registry for other types
            auto name = backend_type_to_name(type);
            if (!name.empty()) {
                return core::backend_registry::instance().create(name);
            }
            return nullptr;
        }
    }
}

/**
 * @brief Convert database_value (variant) to string
 */
static std::string value_to_string(const core::database_value& value) {
    return std::visit([](const auto& v) -> std::string {
        using T = std::decay_t<decltype(v)>;
        if constexpr (std::is_same_v<T, std::string>) {
            return v;
        } else if constexpr (std::is_same_v<T, int64_t>) {
            return std::to_string(v);
        } else if constexpr (std::is_same_v<T, double>) {
            return std::to_string(v);
        } else if constexpr (std::is_same_v<T, bool>) {
            return v ? "true" : "false";
        } else if constexpr (std::is_same_v<T, std::nullptr_t>) {
            return "NULL";
        }
        return "";
    }, value);
}

/**
 * @brief Convert core::database_result to query_result
 */
static query_result convert_result(
    const core::database_result& db_result,
    std::chrono::microseconds exec_time) {

    query_result result;
    result.rows.reserve(db_result.size());

    // Convert each row: map<string, database_value> -> map<string, string>
    for (const auto& db_row : db_result) {
        row_data converted_row;
        for (const auto& [key, value] : db_row) {
            converted_row[key] = value_to_string(value);
        }
        result.rows.push_back(std::move(converted_row));
    }

    result.affected_rows = db_result.size();
    result.execution_time = exec_time;

    return result;
}

// ============================================================================
// Prepared Statement Helpers
// ============================================================================

namespace {

/**
 * @brief Convert query_param vector to database_value vector for prepared statements
 */
std::vector<core::database_value> convert_params(const std::vector<query_param>& params) {
    std::vector<core::database_value> values;
    values.reserve(params.size());
    for (const auto& p : params) {
        if (p.is_null()) {
            values.emplace_back(nullptr);
        } else {
            values.emplace_back(p.get_value());
        }
    }
    return values;
}

/**
 * @brief Check if a SQL query is a SELECT statement
 */
bool is_select_query(const std::string& query) {
    // Skip leading whitespace and find the first keyword
    auto pos = query.find_first_not_of(" \t\n\r");
    if (pos == std::string::npos) return false;
    // Case-insensitive check for SELECT (or WITH which precedes CTEs)
    auto keyword = query.substr(pos, 6);
    for (auto& c : keyword) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return keyword.substr(0, 6) == "select" || keyword.substr(0, 4) == "with";
}

kcenon::common::Result<core::database_result> execute_on_backend(
    core::database_backend& backend,
    const std::string& query,
    const std::vector<query_param>& params) {

    if (params.empty()) {
        if (is_select_query(query)) {
            return backend.select_query(query);
        }
        auto exec_res = backend.execute_query(query);
        if (exec_res.is_err()) {
            return kcenon::common::Result<core::database_result>(exec_res.error());
        }
        return kcenon::common::Result<core::database_result>(core::database_result{});
    }

    auto values = convert_params(params);
    if (is_select_query(query)) {
        return backend.select_prepared(query, values);
    }
    auto exec_res = backend.execute_prepared(query, values);
    if (exec_res.is_err()) {
        return kcenon::common::Result<core::database_result>(exec_res.error());
    }
    return kcenon::common::Result<core::database_result>(core::database_result{});
}

} // anonymous namespace

// ============================================================================
// Transaction Implementation
// ============================================================================

class transaction_impl : public transaction {
public:
    explicit transaction_impl(core::pool::pooled_connection lease)
        : lease_(std::move(lease)), active_(false) {

        if (lease_.valid()) {
            auto result = lease_->begin_transaction();
            if (result.is_ok()) {
                active_ = true;
            } else {
                lease_.mark_broken();
                lease_.release();
            }
        }
    }

    ~transaction_impl() override {
        if (active_ && lease_.valid()) {
            auto result = lease_->rollback_transaction();
            if (result.is_err()) {
                lease_.mark_broken();
            }
            active_ = false;
        }
        lease_.release();
    }

    kcenon::common::Result<query_result> execute(
        const std::string& query,
        const std::vector<query_param>& params) override {

        if (!active_ || !lease_.valid()) {
            return make_error_result<query_result>("Transaction not active", static_cast<int>(error_code::invalid_state), "transaction");
        }

        auto start = std::chrono::steady_clock::now();
        auto db_result = execute_on_backend(*lease_, query, params);
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - start);

        if (db_result.is_err()) {
            return db_result.error();
        }

        auto qr = convert_result(db_result.value(), duration);
        // execute_query / execute_prepared return VoidResult (no row count),
        // so affected_rows stays 0 after convert_result.  For successful DML
        // queries we report at least 1 affected row.
        if (!is_select_query(query) && qr.affected_rows == 0) {
            qr.affected_rows = 1;
        }
        return qr;
    }

    kcenon::common::VoidResult commit() override {
        if (!active_ || !lease_.valid()) {
            return make_error("Transaction not active", static_cast<int>(error_code::invalid_state), "transaction");
        }

        auto result = lease_->commit_transaction();
        if (result.is_err()) {
            return make_error("Commit failed: " + result.error().message, static_cast<int>(error_code::invalid_state), "transaction");
        }

        active_ = false;
        lease_.release();
        return kcenon::common::ok();
    }

    kcenon::common::VoidResult rollback() override {
        if (!active_ || !lease_.valid()) {
            return make_error("Transaction not active", static_cast<int>(error_code::invalid_state), "transaction");
        }

        auto result = lease_->rollback_transaction();
        active_ = false;
        if (result.is_err()) {
            lease_.mark_broken();
            lease_.release();
            return make_error("Rollback failed: " + result.error().message, static_cast<int>(error_code::invalid_state), "transaction");
        }

        lease_.release();
        return kcenon::common::ok();
    }

    bool is_active() const override {
        return active_;
    }

private:
    core::pool::pooled_connection lease_;
    bool active_;
};

// ============================================================================
// PIMPL Implementation
// ============================================================================

class unified_database_system::impl {
public:
    impl(const unified_db_config& config)
        : config_(config)
        , coordinator_(std::make_unique<database_coordinator>(config))
        , backend_type_(backend_type::postgres)
        , connected_(false)
        , initialized_(false)
    {
        // Coordinator initialization is deferred to ensure_initialized()
        // to maintain the no-throw guarantee documented in the public API.
        metrics_.measurement_start = std::chrono::steady_clock::now();
    }

    ~impl() {
        disconnect();
        coordinator_->shutdown();
    }

    // Connection management

    kcenon::common::VoidResult connect(backend_type backend, const std::string& connection_string) {
        {
            std::lock_guard<std::mutex> lock(mutex_);

            auto init_result = ensure_initialized();
            if (!init_result.is_ok()) {
                return init_result;
            }

            if (connected_) {
                return make_error("Already connected", static_cast<int>(error_code::invalid_state), "unified_database_system");
            }
        }

        // Validate backend creation and connectivity before creating pool.
        auto first = create_backend(backend);
        if (!first) {
            return make_error("Unsupported backend type", static_cast<int>(error_code::invalid_argument), "unified_database_system");
        }

        auto parsed_config = core::connection_config::from_string(connection_string);
        auto first_result = first->initialize(parsed_config);
        if (first_result.is_err()) {
            return make_error("Connection failed: " + first_result.error().message, static_cast<int>(error_code::connection_failed), "unified_database_system");
        }

        core::pool::pool_config pool_cfg;
        pool_cfg.max_size = config_.connection_pool.max_connections > 0
            ? config_.connection_pool.max_connections
            : 1;
        pool_cfg.min_size = std::min(config_.connection_pool.min_connections, pool_cfg.max_size);
        pool_cfg.acquire_timeout = std::chrono::duration_cast<std::chrono::milliseconds>(
            config_.connection_pool.connection_timeout);
        pool_cfg.validate_on_acquire = true;

        // Private SQLite :memory: databases are per-connection; keep pool size 1
        // so all queries/transactions share the same in-memory schema cleanly.
        const bool is_private_memory_sqlite =
            (backend == backend_type::sqlite) &&
            (connection_string.empty() || connection_string == ":memory:");
        if (is_private_memory_sqlite) {
            pool_cfg.min_size = 1;
            pool_cfg.max_size = 1;
        }

        struct seed_holder {
            std::mutex seed_mutex;
            std::unique_ptr<core::database_backend> initial_backend;
        };
        auto seed = std::make_shared<seed_holder>();
        if (pool_cfg.min_size >= 1) {
            seed->initial_backend = std::move(first);
        } else {
            first.reset();
        }

        auto factory = [backend, parsed_config, seed]() -> std::unique_ptr<core::database_backend> {
            if (seed) {
                std::lock_guard<std::mutex> g(seed->seed_mutex);
                if (seed->initial_backend) {
                    return std::move(seed->initial_backend);
                }
            }
            auto instance = create_backend(backend);
            if (!instance) {
                return nullptr;
            }
            if (instance->initialize(parsed_config).is_err()) {
                return nullptr;
            }
            return instance;
        };

        auto pool = core::pool::connection_pool::create(std::move(pool_cfg), std::move(factory));

        {
            std::unique_lock<std::mutex> lock(mutex_);
            if (connected_) {
                lock.unlock();
                pool->shutdown();
                return make_error("Already connected", static_cast<int>(error_code::invalid_state), "unified_database_system");
            }
            backend_type_ = backend;
            connection_string_ = connection_string;
            pool_ = std::move(pool);
            connected_.store(true, std::memory_order_release);
        }

        // Log connection outside mutex_
        if (auto* logger = coordinator_->get_logger()) {
            logger->log_connection_event(
                "connected",
                "Connection established to: " + connection_string
            );
        }

        return kcenon::common::ok();
    }

    kcenon::common::VoidResult disconnect() {
        std::shared_ptr<core::pool::connection_pool> pool_to_shutdown;
        std::string conn_str;

        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!connected_.load(std::memory_order_acquire)) {
                return kcenon::common::ok();
            }
            pool_to_shutdown = std::move(pool_);
            conn_str = connection_string_;
            connected_.store(false, std::memory_order_release);
        }

        if (pool_to_shutdown) {
            pool_to_shutdown->shutdown();
        }

        // Log disconnection outside mutex_
        if (auto* logger = coordinator_->get_logger()) {
            logger->log_connection_event(
                "disconnected",
                "Connection closed: " + conn_str
            );
        }

        return kcenon::common::ok();
    }

    bool is_connected() const {
        return connected_.load(std::memory_order_acquire);
    }

    // Query execution (sync)

    kcenon::common::Result<query_result> execute(
        const std::string& query,
        const std::vector<query_param>& params) {

        std::shared_ptr<core::pool::connection_pool> pool;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!connected_.load(std::memory_order_acquire) || !pool_) {
                return make_error_result<query_result>("Not connected to database", static_cast<int>(error_code::invalid_state), "unified_database_system");
            }
            pool = pool_;
        }

        auto lease_result = pool->acquire();
        if (lease_result.is_err()) {
            std::lock_guard<std::mutex> lock(mutex_);
            update_metrics(std::chrono::microseconds{0}, false);
            return lease_result.error();
        }
        auto lease = std::move(lease_result.value());

        // Execute query without holding impl::mutex_
        auto start = std::chrono::steady_clock::now();
        auto db_result = execute_on_backend(*lease, query, params);
        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - start);

        // Return connection to pool before result conversion, logging, and monitoring
        lease.release();

        if (db_result.is_err()) {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                update_metrics(duration, false);
            }
            if (auto* monitor = coordinator_->get_monitor()) {
                monitor->record_query_execution(duration, false);
            }
            return db_result.error();
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            update_metrics(duration, true);
        }

        // Log query outside mutex_
        if (auto* logger = coordinator_->get_logger()) {
            logger->log(
                config_.logger.min_log_level,
                "Query executed: " + query + " (" + std::to_string(duration.count()) + "us)"
            );
        }

        // Record metrics outside mutex_
        if (auto* monitor = coordinator_->get_monitor()) {
            monitor->record_query_execution(duration, true);
        }

        auto qr = convert_result(db_result.value(), duration);
        // execute_query / execute_prepared return VoidResult (no row count),
        // so affected_rows stays 0 after convert_result.  For successful DML
        // queries we report at least 1 affected row.
        if (!is_select_query(query) && qr.affected_rows == 0) {
            qr.affected_rows = 1;
        }
        return qr;
    }

    // Query execution (async)

    std::future<kcenon::common::Result<query_result>> execute_async(
        const std::string& query,
        const std::vector<query_param>& params) {

        // Submit to thread pool
        auto* thread_pool = coordinator_->get_thread_pool();
        if (!thread_pool) {
            std::promise<kcenon::common::Result<query_result>> promise;
            promise.set_value(make_error_result<query_result>("Thread pool not available", static_cast<int>(error_code::invalid_state), "unified_database_system"));
            return promise.get_future();
        }

        // Create task
        return thread_pool->submit([this, query, params]() -> kcenon::common::Result<query_result> {
            return this->execute(query, params);
        });
    }

    std::future<kcenon::common::Result<query_result>> execute_async_priority(
        const std::string& query,
        int priority,
        const std::vector<query_param>& params) {

        auto* thread_pool = coordinator_->get_thread_pool();
        if (!thread_pool) {
            std::promise<kcenon::common::Result<query_result>> promise;
            promise.set_value(make_error_result<query_result>("Thread pool not available", static_cast<int>(error_code::invalid_state), "unified_database_system"));
            return promise.get_future();
        }

        // Note: Priority parameter is currently ignored
        // Backend pattern removed priority support for simplification
        (void)priority; // Suppress unused parameter warning

        return thread_pool->submit([this, query, params]() -> kcenon::common::Result<query_result> {
            return this->execute(query, params);
        });
    }

    // Transaction management

    kcenon::common::Result<std::unique_ptr<transaction>> begin_transaction() {
        std::shared_ptr<core::pool::connection_pool> pool;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!connected_.load(std::memory_order_acquire) || !pool_) {
                return make_error_result<std::unique_ptr<transaction>>("Not connected to database", static_cast<int>(error_code::invalid_state), "unified_database_system");
            }
            pool = pool_;
        }

        auto lease_result = pool->acquire();
        if (lease_result.is_err()) {
            return lease_result.error();
        }

        auto tx_impl = std::make_unique<transaction_impl>(std::move(lease_result.value()));
        if (!tx_impl->is_active()) {
            return make_error_result<std::unique_ptr<transaction>>("Failed to begin transaction", static_cast<int>(error_code::invalid_state), "unified_database_system");
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            ++metrics_.transactions_started;
        }

        std::unique_ptr<transaction> tx = std::move(tx_impl);
        return tx;
    }

    kcenon::common::VoidResult execute_transaction(const std::vector<std::string>& queries) {
        auto tx_result = begin_transaction();
        if (!tx_result.is_ok()) {
            return tx_result.error();
        }

        auto tx = std::move(tx_result.value());

        for (const auto& query : queries) {
            auto result = tx->execute(query, {});
            if (!result.is_ok()) {
                tx->rollback();
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    ++metrics_.transactions_rolled_back;
                }
                return result.error();
            }
        }

        auto commit_result = tx->commit();
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (commit_result.is_ok()) {
                ++metrics_.transactions_committed;
            } else {
                ++metrics_.transactions_rolled_back;
            }
        }

        return commit_result;
    }

    // Monitoring

    database_metrics get_metrics() const {
        database_metrics snapshot;
        std::shared_ptr<core::pool::connection_pool> pool;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            snapshot = metrics_;
            pool = pool_;
        }

        if (pool) {
            const auto pstats = pool->stats();
            snapshot.pool_size = pstats.total_connections;
            snapshot.active_connections = pstats.active_connections;
            snapshot.idle_connections = pstats.idle_connections;
            snapshot.wait_queue_size = pstats.waiters;
        }

        return snapshot;
    }

    health_check check_health() const {
        bool connected = false;
        std::shared_ptr<core::pool::connection_pool> pool;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            connected = connected_.load(std::memory_order_acquire);
            pool = pool_;
        }

        health_check health;
        health.last_check = std::chrono::steady_clock::now();
        health.is_connected = connected;

        // Check coordinator health
        auto coord_health = coordinator_->check_health();
        if (coord_health.is_ok() && coord_health.value()) {
            health.logger_healthy = true;
            health.monitor_healthy = true;
            health.thread_pool_healthy = true;
        }

        if (pool && !pool->is_shut_down()) {
            const auto pstats = pool->stats();
            health.connection_pool_healthy = true;
            health.connection_pool_utilization = (pstats.total_connections > 0)
                ? static_cast<double>(pstats.active_connections) / static_cast<double>(pstats.total_connections)
                : 0.0;
        } else {
            health.connection_pool_healthy = !connected;
            health.connection_pool_utilization = 0.0;
        }

        // Determine overall health
        if (!connected) {
            health.status = health_status::failed;
            health.issues.push_back("Not connected to database");
        } else {
            health.status = health_status::healthy;
        }

        return health;
    }

    void reset_metrics() {
        std::lock_guard<std::mutex> lock(mutex_);
        metrics_ = database_metrics{};
        metrics_.measurement_start = std::chrono::steady_clock::now();
    }

    // Configuration access

    const unified_db_config& get_config() const {
        return config_;
    }

    backend_type get_backend_type() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return backend_type_;
    }

    unified_database_system::pool_stats get_pool_stats() const {
        std::shared_ptr<core::pool::connection_pool> pool;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!connected_.load(std::memory_order_acquire) || !pool_) {
                return unified_database_system::pool_stats{};
            }
            pool = pool_;
        }

        const auto pstats = pool->stats();
        unified_database_system::pool_stats stats;
        stats.total_connections = pstats.total_connections;
        stats.active_connections = pstats.active_connections;
        stats.idle_connections = pstats.idle_connections;
        stats.wait_queue_size = pstats.waiters;
        stats.utilization_percent = (pstats.total_connections > 0)
            ? (static_cast<double>(pstats.active_connections) / static_cast<double>(pstats.total_connections)) * 100.0
            : 0.0;

        return stats;
    }

    // Query builder

    query_builder create_query_builder() const {
        return query_builder{database_types::sqlite};
    }

private:
    kcenon::common::VoidResult ensure_initialized() {
        if (initialized_) {
            return kcenon::common::ok();
        }
        auto init_result = coordinator_->initialize();
        if (!init_result.is_ok()) {
            return make_error("Failed to initialize database coordinator: " +
                init_result.error().message, static_cast<int>(error_code::invalid_state), "unified_database_system");
        }
        initialized_ = true;
        return kcenon::common::ok();
    }

    void update_metrics(std::chrono::microseconds latency, bool success) {
        ++metrics_.total_queries;

        if (success) {
            ++metrics_.successful_queries;
        } else {
            ++metrics_.failed_queries;
        }

        // Update latency stats
        if (metrics_.min_latency == std::chrono::microseconds{0} ||
            latency < metrics_.min_latency) {
            metrics_.min_latency = latency;
        }

        if (latency > metrics_.max_latency) {
            metrics_.max_latency = latency;
        }

        // Exponential Moving Average (EMA) with alpha = 0.1 (gives more weight to recent values)
        // EMA formula: EMA_new = alpha * value + (1 - alpha) * EMA_old
        constexpr double alpha = 0.1;
        if (metrics_.total_queries == 1) {
            // First query: initialize with actual latency
            metrics_.average_latency = latency;
        } else {
            // Subsequent queries: apply EMA formula
            auto current_avg_us = metrics_.average_latency.count();
            auto new_latency_us = latency.count();
            auto ema_us = static_cast<int64_t>(alpha * new_latency_us + (1.0 - alpha) * current_avg_us);
            metrics_.average_latency = std::chrono::microseconds{ema_us};
        }

        // Calculate throughput
        auto duration = std::chrono::steady_clock::now() - metrics_.measurement_start;
        auto seconds = std::chrono::duration_cast<std::chrono::seconds>(duration).count();
        if (seconds > 0) {
            metrics_.queries_per_second = static_cast<double>(metrics_.total_queries) / seconds;
        }

        // Check for slow query
        if (latency > config_.logger.slow_query_threshold) {
            ++metrics_.slow_queries;
        }
    }

    unified_db_config config_;
    std::unique_ptr<database_coordinator> coordinator_;

    backend_type backend_type_;
    std::string connection_string_;
    std::atomic<bool> connected_;
    bool initialized_;

    std::shared_ptr<core::pool::connection_pool> pool_;

    database_metrics metrics_;

    mutable std::mutex mutex_;
};

// ============================================================================
// unified_database_system Implementation
// ============================================================================

// Constructors

unified_database_system::unified_database_system()
    : unified_database_system(unified_db_config{}) {
}

unified_database_system::unified_database_system(const unified_db_config& config)
    : pimpl_(std::make_unique<impl>(config)) {
}

unified_database_system::~unified_database_system() = default;

unified_database_system::unified_database_system(unified_database_system&&) noexcept = default;
unified_database_system& unified_database_system::operator=(unified_database_system&&) noexcept = default;

// Connection management

kcenon::common::VoidResult unified_database_system::connect(const std::string& connection_string) {
    return pimpl_->connect(backend_type::postgres, connection_string);
}

kcenon::common::VoidResult unified_database_system::connect(
    backend_type backend,
    const std::string& connection_string) {
    return pimpl_->connect(backend, connection_string);
}

kcenon::common::VoidResult unified_database_system::disconnect() {
    return pimpl_->disconnect();
}

bool unified_database_system::is_connected() const {
    return pimpl_->is_connected();
}

// Query execution (sync)

kcenon::common::Result<query_result> unified_database_system::execute(
    const std::string& query,
    const std::vector<query_param>& params) {
    return pimpl_->execute(query, params);
}

kcenon::common::Result<query_result> unified_database_system::select(
    const std::string& query,
    const std::vector<query_param>& params) {
    return pimpl_->execute(query, params);
}

kcenon::common::Result<size_t> unified_database_system::insert(
    const std::string& query,
    const std::vector<query_param>& params) {
    auto result = pimpl_->execute(query, params);
    if (result.is_ok()) {
        return result.value().affected_rows;
    }
    return result.error();
}

kcenon::common::Result<size_t> unified_database_system::update(
    const std::string& query,
    const std::vector<query_param>& params) {
    auto result = pimpl_->execute(query, params);
    if (result.is_ok()) {
        return result.value().affected_rows;
    }
    return result.error();
}

kcenon::common::Result<size_t> unified_database_system::remove(
    const std::string& query,
    const std::vector<query_param>& params) {
    auto result = pimpl_->execute(query, params);
    if (result.is_ok()) {
        return result.value().affected_rows;
    }
    return result.error();
}

// Query execution (async)

std::future<kcenon::common::Result<query_result>> unified_database_system::execute_async(
    const std::string& query,
    const std::vector<query_param>& params) {
    return pimpl_->execute_async(query, params);
}

std::future<kcenon::common::Result<query_result>> unified_database_system::execute_async_priority(
    const std::string& query,
    int priority,
    const std::vector<query_param>& params) {
    return pimpl_->execute_async_priority(query, priority, params);
}

// Transaction management

kcenon::common::Result<std::unique_ptr<transaction>> unified_database_system::begin_transaction() {
    return pimpl_->begin_transaction();
}

kcenon::common::VoidResult unified_database_system::execute_transaction(
    const std::vector<std::string>& queries) {
    return pimpl_->execute_transaction(queries);
}

// Monitoring

database_metrics unified_database_system::get_metrics() const {
    return pimpl_->get_metrics();
}

health_check unified_database_system::check_health() const {
    return pimpl_->check_health();
}

void unified_database_system::reset_metrics() {
    pimpl_->reset_metrics();
}

// Configuration access

const unified_db_config& unified_database_system::get_config() const {
    return pimpl_->get_config();
}

backend_type unified_database_system::get_backend_type() const {
    return pimpl_->get_backend_type();
}

unified_database_system::pool_stats unified_database_system::get_pool_stats() const {
    return pimpl_->get_pool_stats();
}

// Query builder

query_builder unified_database_system::create_query_builder() const {
    return pimpl_->create_query_builder();
}

// ============================================================================
// Builder Implementation
// ============================================================================

unified_database_system::builder::builder() {
    // Set smart defaults
    config_.connection_pool.min_connections = 2;
    config_.connection_pool.max_connections = 10;
    config_.connection_pool.connection_timeout = std::chrono::seconds(5);

    config_.logger.min_log_level = db_log_level::info;
    config_.logger.enable_file_logging = true;
    config_.logger.log_directory = "./logs";
    config_.logger.slow_query_threshold = std::chrono::milliseconds(1000);

    config_.monitoring.enable_metrics = true;
    config_.monitoring.metrics_interval = std::chrono::seconds(60);

    config_.thread.thread_count = 4;
}

unified_database_system::builder& unified_database_system::builder::set_backend(
    backend_type type) {
    config_.database.type = type;
    return *this;
}

unified_database_system::builder& unified_database_system::builder::set_connection_string(
    const std::string& conn_str) {
    connection_string_ = conn_str;
    return *this;
}

unified_database_system::builder& unified_database_system::builder::set_pool_size(
    size_t min_size,
    size_t max_size) {
    config_.connection_pool.min_connections = min_size;
    config_.connection_pool.max_connections = max_size;
    return *this;
}

unified_database_system::builder& unified_database_system::builder::enable_logging(
    db_log_level level,
    const std::string& log_dir) {
    config_.logger.min_log_level = level;
    config_.logger.log_directory = log_dir;
    config_.logger.enable_file_logging = true;
    return *this;
}

unified_database_system::builder& unified_database_system::builder::enable_monitoring(
    bool enable) {
    config_.monitoring.enable_metrics = enable;
    return *this;
}

unified_database_system::builder& unified_database_system::builder::enable_async(
    size_t worker_threads) {
    config_.thread.thread_count = worker_threads;
    return *this;
}

unified_database_system::builder& unified_database_system::builder::set_slow_query_threshold(
    std::chrono::milliseconds threshold) {
    config_.logger.slow_query_threshold = threshold;
    return *this;
}

kcenon::common::Result<std::unique_ptr<unified_database_system>> unified_database_system::builder::build() {
    auto system = std::make_unique<unified_database_system>(config_);

    // Auto-connect if connection string provided
    if (!connection_string_.empty()) {
        auto result = system->connect(config_.database.type, connection_string_);
        if (!result.is_ok()) {
            return make_error_result<std::unique_ptr<unified_database_system>>(
                "Failed to connect: " + result.error().message,
                result.error().code,
                "unified_database_system"
            );
        }
    }

    return kcenon::common::ok(std::move(system));
}

unified_database_system::builder unified_database_system::create_builder() {
    return builder{};
}

} // namespace kcenon::database::integrated
