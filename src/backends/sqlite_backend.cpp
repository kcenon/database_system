// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

#include <kcenon/database/backends/sqlite_backend.h>
#include <kcenon/database/core/result.h>

#ifdef USE_SQLITE
#include <sqlite3.h>
#endif

#include <sstream>
#include <iomanip>
#include <variant>
#include <iostream>
#include <list>
#include <unordered_map>
#include <vector>

#include <kcenon/database/utils/backend_logger.h>

namespace
{
const database::utils::backend_logger logger_("SQLite");

#ifdef USE_SQLITE
constexpr std::size_t kPreparedStmtCacheCapacity = 64;
constexpr std::size_t kSelectStmtCacheCapacity = 32;

class lru_stmt_cache
{
public:
	explicit lru_stmt_cache(std::size_t capacity) : capacity_(capacity) {}

	~lru_stmt_cache()
	{
		clear();
	}

	lru_stmt_cache(const lru_stmt_cache&) = delete;
	lru_stmt_cache& operator=(const lru_stmt_cache&) = delete;

	sqlite3_stmt* acquire_or_prepare(sqlite3* db, const std::string& query, int& out_rc)
	{
		auto it = map_.find(query);
		if (it != map_.end()) {
			lru_.splice(lru_.begin(), lru_, it->second);
			out_rc = SQLITE_OK;
			return it->second->second;
		}

		sqlite3_stmt* stmt = nullptr;
		out_rc = sqlite3_prepare_v2(
			db, query.c_str(), static_cast<int>(query.size()), &stmt, nullptr);
		if (out_rc != SQLITE_OK) {
			if (stmt != nullptr) {
				sqlite3_finalize(stmt);
			}
			return nullptr;
		}
		if (stmt == nullptr) {
			return nullptr;
		}

		if (lru_.size() >= capacity_) {
			auto last = std::prev(lru_.end());
			sqlite3_finalize(last->second);
			map_.erase(last->first);
			lru_.erase(last);
		}

		lru_.emplace_front(query, stmt);
		map_.emplace(lru_.front().first, lru_.begin());
		return stmt;
	}

	void clear() noexcept
	{
		map_.clear();
		for (auto& entry : lru_) {
			if (entry.second != nullptr) {
				sqlite3_finalize(entry.second);
			}
		}
		lru_.clear();
	}

private:
	using entry_list = std::list<std::pair<std::string, sqlite3_stmt*>>;

	std::size_t capacity_;
	entry_list lru_;
	std::unordered_map<std::string, entry_list::iterator> map_;
};

struct stmt_reset_guard
{
	sqlite3_stmt* stmt{nullptr};

	~stmt_reset_guard() noexcept
	{
		if (stmt != nullptr) {
			sqlite3_reset(stmt);
			sqlite3_clear_bindings(stmt);
		}
	}
};

int bind_sqlite_params(
	sqlite3_stmt* stmt,
	const std::vector<database::core::database_value>& params,
	std::size_t& failed_index)
{
	for (std::size_t i = 0; i < params.size(); ++i) {
		const int bind_idx = static_cast<int>(i + 1); // SQLite uses 1-based indexing
		int bind_rc = SQLITE_OK;

		std::visit([&bind_rc, stmt, bind_idx](const auto& v) {
			using T = std::decay_t<decltype(v)>;
			if constexpr (std::is_same_v<T, std::nullptr_t>) {
				bind_rc = sqlite3_bind_null(stmt, bind_idx);
			} else if constexpr (std::is_same_v<T, bool>) {
				bind_rc = sqlite3_bind_int(stmt, bind_idx, v ? 1 : 0);
			} else if constexpr (std::is_same_v<T, int64_t>) {
				bind_rc = sqlite3_bind_int64(stmt, bind_idx, v);
			} else if constexpr (std::is_same_v<T, double>) {
				bind_rc = sqlite3_bind_double(stmt, bind_idx, v);
			} else if constexpr (std::is_same_v<T, std::string>) {
				// Safe with SQLITE_STATIC because stmt_reset_guard calls
				// sqlite3_reset + sqlite3_clear_bindings before params leaves scope.
				bind_rc = sqlite3_bind_text(
					stmt, bind_idx, v.c_str(), static_cast<int>(v.size()), SQLITE_STATIC);
			}
		}, params[i]);

		if (bind_rc != SQLITE_OK) {
			failed_index = i + 1;
			return bind_rc;
		}
	}
	return SQLITE_OK;
}

database::core::database_value read_sqlite_column(sqlite3_stmt* sqlite_stmt, int column_index)
{
	const int sqlite_type = sqlite3_column_type(sqlite_stmt, column_index);

	switch (sqlite_type) {
		case SQLITE_INTEGER:
			return static_cast<int64_t>(sqlite3_column_int64(sqlite_stmt, column_index));

		case SQLITE_FLOAT:
			return sqlite3_column_double(sqlite_stmt, column_index);

		case SQLITE_TEXT: {
			const char* text = reinterpret_cast<const char*>(
				sqlite3_column_text(sqlite_stmt, column_index));
			const int text_bytes = sqlite3_column_bytes(sqlite_stmt, column_index);
			if (text && text_bytes > 0) {
				return std::string(text, static_cast<std::size_t>(text_bytes));
			}
			return std::string();
		}

		case SQLITE_BLOB: {
			const void* blob = sqlite3_column_blob(sqlite_stmt, column_index);
			const int blob_size = sqlite3_column_bytes(sqlite_stmt, column_index);
			if (blob && blob_size > 0) {
				const char* blob_chars = static_cast<const char*>(blob);
				return std::string(blob_chars, static_cast<std::size_t>(blob_size));
			}
			return std::string();
		}

		case SQLITE_NULL:
		default:
			return nullptr;
	}
}

void collect_sqlite_rows(
	sqlite3_stmt* stmt,
	database::core::database_result& result,
	int& out_rc)
{
	int column_count = 0;
	std::vector<std::string> column_names;

	while ((out_rc = sqlite3_step(stmt)) == SQLITE_ROW) {
		if (column_names.empty()) {
			column_count = sqlite3_column_count(stmt);
			column_names.reserve(static_cast<std::size_t>(column_count));
			for (int i = 0; i < column_count; ++i) {
				const char* name = sqlite3_column_name(stmt, i);
				column_names.emplace_back(name ? name : "");
			}
		}

		database::core::database_row row;
		for (int i = 0; i < column_count; ++i) {
			row.insert_or_assign(
				column_names[static_cast<std::size_t>(i)],
				read_sqlite_column(stmt, i));
		}
		result.push_back(std::move(row));
	}
}
#endif
}

namespace kcenon::database
{
namespace backends
{

struct sqlite_backend::stmt_cache
{
#ifdef USE_SQLITE
	lru_stmt_cache prepared{kPreparedStmtCacheCapacity};
	lru_stmt_cache select{kSelectStmtCacheCapacity};
#endif
	void clear() noexcept
	{
#ifdef USE_SQLITE
		prepared.clear();
		select.clear();
#endif
	}
};

void sqlite_backend::stmt_cache_deleter::operator()(stmt_cache* ptr) const noexcept
{
	delete ptr;
}

sqlite_backend::sqlite_backend()
	: connection_(nullptr)
{
}

sqlite_backend::~sqlite_backend() noexcept
{
	shutdown_before_derived_destruction();
}

kcenon::common::VoidResult sqlite_backend::do_initialize(const core::connection_config& config)
{
	connection_config_ = config;

	// Use database field as file path, default to ":memory:" for in-memory database
	std::string db_path = config.database.empty() ? ":memory:" : config.database;

#ifdef USE_SQLITE
	std::lock_guard<std::recursive_mutex> lock(sqlite_mutex_);
	try {
		if (stmt_cache_) {
			stmt_cache_->clear();
		} else {
			stmt_cache_.reset(new stmt_cache());
		}

		sqlite3* db = nullptr;

		// Open or create the database
		int result = sqlite3_open(db_path.c_str(), &db);
		connection_ = db;

		if (result != SQLITE_OK) {
			last_error_ = std::string("Connection failed: ") + sqlite3_errmsg(db);
			logger_.error("do_initialize", last_error_);
			if (db) {
				sqlite3_close(db);
			}
			connection_ = nullptr;
			return kcenon::common::error_info{
				static_cast<int>(database::error_code::connection_failed),
				last_error_,
				"sqlite_backend"
			};
		}

		// Enable foreign key constraints
		char* error_msg = nullptr;
		if (sqlite3_exec(db, "PRAGMA foreign_keys = ON", nullptr, nullptr, &error_msg) != SQLITE_OK) {
			logger_.warning(std::string("Failed to enable foreign key constraints: ") + (error_msg ? error_msg : ""));
			if (error_msg) sqlite3_free(error_msg);
		}

		last_error_.clear();
		return kcenon::common::ok();
	} catch (const std::exception& e) {
		if (stmt_cache_) {
			stmt_cache_->clear();
		}
		if (connection_) {
			sqlite3_close(static_cast<sqlite3*>(connection_));
			connection_ = nullptr;
		}
		last_error_ = std::string("Connection error: ") + e.what();
		logger_.error("do_initialize", last_error_);
	}
#else
	logger_.warning("SQLite support not compiled. Mock mode enabled.");
	// Mock mode for testing without SQLite
	last_error_.clear();
	return kcenon::common::ok();
#endif

	if (last_error_.empty()) {
		last_error_ = "Failed to connect to SQLite database";
	}
	return kcenon::common::error_info{
		static_cast<int>(database::error_code::connection_failed),
		last_error_,
		"sqlite_backend"
	};
}

kcenon::common::VoidResult sqlite_backend::do_shutdown()
{
	// Rollback any active transaction before disconnecting
	if (in_transaction_) {
		rollback_transaction();
	}

#ifdef USE_SQLITE
	std::lock_guard<std::recursive_mutex> lock(sqlite_mutex_);
	if (stmt_cache_) {
		stmt_cache_->clear();
	}
	if (connection_) {
		sqlite3* db = static_cast<sqlite3*>(connection_);
		int result = sqlite3_close(db);
		connection_ = nullptr;
		if (result != SQLITE_OK) {
			last_error_ = "Failed to close SQLite database";
			return kcenon::common::error_info{
				static_cast<int>(database::error_code::connection_failed),
				last_error_,
				"sqlite_backend"
			};
		}
	}
#endif

	last_error_.clear();
	return kcenon::common::ok();
}

core::database_value sqlite_backend::convert_sqlite_value(void* stmt, int column_index)
{
#ifdef USE_SQLITE
	return read_sqlite_column(static_cast<sqlite3_stmt*>(stmt), column_index);
#else
	(void)stmt;
	(void)column_index;
	return nullptr;
#endif
}

unsigned int sqlite_backend::execute_modification_query(const std::string& query_string)
{
#ifdef USE_SQLITE
	if (!connection_) return 0;
	std::lock_guard<std::recursive_mutex> lock(sqlite_mutex_);
	try {
		sqlite3* db = static_cast<sqlite3*>(connection_);
		char* error_msg = nullptr;

		int result = sqlite3_exec(db, query_string.c_str(), nullptr, nullptr, &error_msg);

		if (result != SQLITE_OK) {
			last_error_ = std::string("Modification query failed: ") + (error_msg ? error_msg : "Unknown error");
			logger_.error("execute_modification_query", last_error_);
			if (error_msg) sqlite3_free(error_msg);
			return 0;
		}

		last_error_.clear();
		return static_cast<unsigned int>(sqlite3_changes(db));
	} catch (const std::exception& e) {
		last_error_ = std::string("Modification query error: ") + e.what();
		logger_.error("execute_modification_query", last_error_);
	}
#else
	logger_.warning("SQLite support not compiled. Modification query: " + query_string.substr(0, 20) + "...");
	return 1; // Mock: return 1 affected row
#endif
	return 0;
}

kcenon::common::Result<core::database_result> sqlite_backend::select_query(const std::string& query_string)
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"sqlite_backend"
		};
	}

	core::database_result result;

#ifdef USE_SQLITE
	if (!connection_) {
		last_error_ = "No active connection";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::connection_failed),
			last_error_,
			"sqlite_backend"
		};
	}
	std::lock_guard<std::recursive_mutex> lock(sqlite_mutex_);
	try {
		sqlite3* db = static_cast<sqlite3*>(connection_);
		if (!stmt_cache_) {
			stmt_cache_.reset(new stmt_cache());
		}

		int prepare_result = SQLITE_OK;
		sqlite3_stmt* stmt = stmt_cache_->select.acquire_or_prepare(db, query_string, prepare_result);
		if (prepare_result != SQLITE_OK) {
			last_error_ = std::string("Prepare failed: ") + sqlite3_errmsg(db);
			logger_.error("select_query", last_error_);
			return kcenon::common::error_info{
				static_cast<int>(database::error_code::query_failed),
				last_error_,
				"sqlite_backend"
			};
		}
		if (stmt == nullptr) {
			last_error_.clear();
			return result;
		}

		stmt_reset_guard guard{stmt};

		int rc = SQLITE_OK;
		collect_sqlite_rows(stmt, result, rc);

		if (rc != SQLITE_DONE) {
			last_error_ = std::string("Step error: ") + sqlite3_errmsg(db);
			logger_.error("select_query", last_error_);
			return kcenon::common::error_info{
				static_cast<int>(database::error_code::query_failed),
				last_error_,
				"sqlite_backend"
			};
		}
	} catch (const std::exception& e) {
		last_error_ = std::string("Select query error: ") + e.what();
		logger_.error("select_query", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"sqlite_backend"
		};
	}
#else
	logger_.warning("SQLite support not compiled. Select query: " + query_string.substr(0, 20) + "...");
	// Return mock data for testing
	if (query_string.find("SELECT") != std::string::npos) {
		core::database_row mock_row;
		mock_row["id"] = int64_t(1);
		mock_row["name"] = std::string("sqlite_mock_data");
		mock_row["active"] = true;
		result.push_back(mock_row);
	}
#endif

	last_error_.clear();
	return result;
}

kcenon::common::VoidResult sqlite_backend::execute_query(const std::string& query_string)
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"sqlite_backend"
		};
	}

#ifdef USE_SQLITE
	if (!connection_) {
		last_error_ = "No active SQLite connection";
		logger_.error("execute_query", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::connection_failed),
			last_error_,
			"sqlite_backend"
		};
	}

	std::lock_guard<std::recursive_mutex> lock(sqlite_mutex_);
	sqlite3* db = static_cast<sqlite3*>(connection_);

	char* error_msg = nullptr;
	int result = sqlite3_exec(db, query_string.c_str(), nullptr, nullptr, &error_msg);

	if (result != SQLITE_OK) {
		last_error_ = std::string("Execute error: ") + (error_msg ? error_msg : "Unknown error");
		logger_.error("execute_query", last_error_);
		if (error_msg) sqlite3_free(error_msg);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"sqlite_backend"
		};
	}

	last_error_.clear();
	return kcenon::common::ok();
#else
	// Mock execution
	logger_.info("SQLite support not compiled. Mock execute: " + query_string);
	last_error_.clear();
	return kcenon::common::ok();
#endif
}

kcenon::common::Result<core::database_result> sqlite_backend::select_prepared(
	const std::string& query,
	const std::vector<core::database_value>& params)
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"sqlite_backend"
		};
	}

	core::database_result result;

#ifdef USE_SQLITE
	if (!connection_) {
		last_error_ = "No active connection";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::connection_failed),
			last_error_,
			"sqlite_backend"
		};
	}

	std::lock_guard<std::recursive_mutex> lock(sqlite_mutex_);
	sqlite3* db = static_cast<sqlite3*>(connection_);
	if (!stmt_cache_) {
		stmt_cache_.reset(new stmt_cache());
	}

	int rc = SQLITE_OK;
	sqlite3_stmt* stmt = stmt_cache_->prepared.acquire_or_prepare(db, query, rc);
	if (rc != SQLITE_OK) {
		last_error_ = std::string("Prepare error: ") + sqlite3_errmsg(db);
		logger_.error("select_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"sqlite_backend"
		};
	}
	if (stmt == nullptr) {
		last_error_ = "Empty prepared statement";
		logger_.error("select_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"sqlite_backend"
		};
	}

	stmt_reset_guard guard{stmt};

	// Bind parameters
	std::size_t failed_idx = 0;
	if (bind_sqlite_params(stmt, params, failed_idx) != SQLITE_OK) {
		last_error_ = std::string("Bind error at param ") + std::to_string(failed_idx)
			+ ": " + sqlite3_errmsg(db);
		logger_.error("select_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"sqlite_backend"
		};
	}

	// Collect results (column metadata hoisted after first sqlite3_step)
	collect_sqlite_rows(stmt, result, rc);

	if (rc != SQLITE_DONE) {
		last_error_ = std::string("Step error: ") + sqlite3_errmsg(db);
		logger_.error("select_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"sqlite_backend"
		};
	}
#else
	return database_backend::select_prepared(query, params);
#endif

	last_error_.clear();
	return result;
}

kcenon::common::VoidResult sqlite_backend::execute_prepared(
	const std::string& query,
	const std::vector<core::database_value>& params)
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"sqlite_backend"
		};
	}

#ifdef USE_SQLITE
	if (!connection_) {
		last_error_ = "No active SQLite connection";
		logger_.error("execute_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::connection_failed),
			last_error_,
			"sqlite_backend"
		};
	}

	std::lock_guard<std::recursive_mutex> lock(sqlite_mutex_);
	sqlite3* db = static_cast<sqlite3*>(connection_);
	if (!stmt_cache_) {
		stmt_cache_.reset(new stmt_cache());
	}

	int rc = SQLITE_OK;
	sqlite3_stmt* stmt = stmt_cache_->prepared.acquire_or_prepare(db, query, rc);
	if (rc != SQLITE_OK) {
		last_error_ = std::string("Prepare error: ") + sqlite3_errmsg(db);
		logger_.error("execute_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"sqlite_backend"
		};
	}
	if (stmt == nullptr) {
		last_error_ = "Empty prepared statement";
		logger_.error("execute_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"sqlite_backend"
		};
	}

	stmt_reset_guard guard{stmt};

	std::size_t failed_idx = 0;
	if (bind_sqlite_params(stmt, params, failed_idx) != SQLITE_OK) {
		last_error_ = std::string("Bind error at param ") + std::to_string(failed_idx)
			+ ": " + sqlite3_errmsg(db);
		logger_.error("execute_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"sqlite_backend"
		};
	}

	rc = sqlite3_step(stmt);

	if (rc != SQLITE_DONE && rc != SQLITE_ROW) {
		last_error_ = std::string("Execute prepared error: ") + sqlite3_errmsg(db);
		logger_.error("execute_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"sqlite_backend"
		};
	}

	last_error_.clear();
	return kcenon::common::ok();
#else
	return database_backend::execute_prepared(query, params);
#endif
}

kcenon::common::VoidResult sqlite_backend::begin_transaction()
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"sqlite_backend"
		};
	}

	if (in_transaction_) {
		last_error_ = "Transaction already active";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"sqlite_backend"
		};
	}

	auto result = execute_query("BEGIN TRANSACTION");
	if (result.is_err()) {
		return result;
	}

	in_transaction_ = true;
	last_error_.clear();
	return kcenon::common::ok();
}

kcenon::common::VoidResult sqlite_backend::commit_transaction()
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"sqlite_backend"
		};
	}

	if (!in_transaction_) {
		last_error_ = "No active transaction";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"sqlite_backend"
		};
	}

	auto result = execute_query("COMMIT");
	if (result.is_err()) {
		return result;
	}

	in_transaction_ = false;
	last_error_.clear();
	return kcenon::common::ok();
}

kcenon::common::VoidResult sqlite_backend::rollback_transaction()
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"sqlite_backend"
		};
	}

	if (!in_transaction_) {
		// Not an error - already rolled back or never started
		return kcenon::common::ok();
	}

	auto result = execute_query("ROLLBACK");
	in_transaction_ = false; // Force state reset even on error

	if (result.is_err()) {
		return result;
	}

	last_error_.clear();
	return kcenon::common::ok();
}

bool sqlite_backend::in_transaction() const
{
	return in_transaction_;
}

std::string sqlite_backend::last_error() const
{
	return last_error_;
}

std::map<std::string, std::string> sqlite_backend::connection_info() const
{
	std::map<std::string, std::string> info;
	info["backend"] = "sqlite";
	info["database"] = connection_config_.database;
	info["initialized"] = initialized_ ? "true" : "false";
	info["in_transaction"] = in_transaction_ ? "true" : "false";
	return info;
}

} // namespace backends
} // namespace kcenon::database

// Auto-registration with backend_registry when SQLite support is compiled in
#ifdef USE_SQLITE
namespace {
	database::core::backend_registrar<database::backends::sqlite_backend> sqlite_registrar("sqlite");
}
#endif
