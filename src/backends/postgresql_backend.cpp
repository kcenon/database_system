// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

#include <kcenon/database/backends/postgresql_backend.h>
#include <kcenon/database/core/result.h>
#include "backends/pg_result_utils.h"

#ifdef USE_POSTGRESQL
#include <pqxx/pqxx>
#elif defined(HAVE_LIBPQ)
#include "libpq-fe.h"
#endif

#include <sstream>
#include <iomanip>
#include <variant>
#include <iostream>
#include <cctype>
#include <cstring>
#include <list>
#include <unordered_map>

#include <kcenon/database/utils/backend_logger.h>

namespace
{
const database::utils::backend_logger logger_("PostgreSQL");
constexpr std::size_t kPgPreparedCacheCapacity = 64;

#ifdef USE_POSTGRESQL
void build_pqxx_params(
	const std::vector<database::core::database_value>& params,
	pqxx::params& pq_params)
{
	for (const auto& val : params) {
		std::visit([&pq_params](const auto& v) {
			using T = std::decay_t<decltype(v)>;
			if constexpr (std::is_same_v<T, std::nullptr_t>) {
				pq_params.append();
			} else if constexpr (std::is_same_v<T, bool>) {
				pq_params.append(v);
			} else if constexpr (std::is_same_v<T, int64_t>) {
				pq_params.append(v);
			} else if constexpr (std::is_same_v<T, double>) {
				pq_params.append(v);
			} else if constexpr (std::is_same_v<T, std::string>) {
				pq_params.append(v);
			}
		}, val);
	}
}
#elif defined(HAVE_LIBPQ)
void build_libpq_params(
	const std::vector<database::core::database_value>& params,
	std::vector<std::string>& param_strings,
	std::vector<const char*>& param_values)
{
	param_strings.reserve(params.size());
	param_values.reserve(params.size());

	for (const auto& val : params) {
		std::visit([&param_strings, &param_values](const auto& v) {
			using T = std::decay_t<decltype(v)>;
			if constexpr (std::is_same_v<T, std::nullptr_t>) {
				param_strings.emplace_back();
				param_values.push_back(nullptr);
			} else if constexpr (std::is_same_v<T, bool>) {
				param_strings.emplace_back(v ? "t" : "f");
				param_values.push_back(param_strings.back().c_str());
			} else if constexpr (std::is_same_v<T, std::string>) {
				param_strings.push_back(v);
				param_values.push_back(param_strings.back().c_str());
			} else if constexpr (std::is_same_v<T, int64_t>) {
				std::string buf;
				database::detail::append_int64(buf, v);
				param_strings.push_back(std::move(buf));
				param_values.push_back(param_strings.back().c_str());
			} else if constexpr (std::is_same_v<T, double>) {
				std::string buf;
				database::detail::append_double(buf, v);
				param_strings.push_back(std::move(buf));
				param_values.push_back(param_strings.back().c_str());
			}
		}, val);
	}
}

// Case-insensitive check: does `query` begin with `keyword` (surrounded by
// whitespace/EOS/semicolon)? Used to detect BEGIN / COMMIT / ROLLBACK /
// ROLLBACK TO ... transaction-control statements in execute_query so the
// persistent pqxx::work can be opened, committed, or aborted across calls.
bool query_starts_with(const std::string& query, const char* keyword) {
	const std::size_t n = std::strlen(keyword);
	std::size_t i = 0;
	while (i < query.size() &&
	       std::isspace(static_cast<unsigned char>(query[i]))) {
		++i;
	}
	if (query.size() - i < n) {
		return false;
	}
	for (std::size_t k = 0; k < n; ++k) {
		if (std::tolower(static_cast<unsigned char>(query[i + k])) !=
		    std::tolower(static_cast<unsigned char>(keyword[k]))) {
			return false;
		}
	}
	if (i + n == query.size()) {
		return true;
	}
	const char c = query[i + n];
	return std::isspace(static_cast<unsigned char>(c)) || c == ';';
}
#endif
}

namespace kcenon::database
{
namespace backends
{

struct postgresql_backend::prepared_cache
{
	using entry_list = std::list<std::pair<std::string, std::string>>;

	entry_list lru;
	std::unordered_map<std::string, entry_list::iterator> map;
	std::vector<std::string> pending_deallocations;
	std::uint64_t next_stmt_id{0};

	void clear() noexcept
	{
		map.clear();
		lru.clear();
		pending_deallocations.clear();
		next_stmt_id = 0;
	}

	void evict(const std::string& query)
	{
		auto it = map.find(query);
		if (it != map.end()) {
			lru.erase(it->second);
			map.erase(it);
		}
	}
};

void postgresql_backend::prepared_cache_deleter::operator()(prepared_cache* ptr) const noexcept
{
	delete ptr;
}

postgresql_backend::postgresql_backend()
	: connection_(nullptr)
{
}

postgresql_backend::~postgresql_backend() noexcept
{
	shutdown_before_derived_destruction();
}

void postgresql_backend::flush_pending_deallocations()
{
	if (!prepared_cache_ || prepared_cache_->pending_deallocations.empty() || connection_ == nullptr) {
		return;
	}

#ifdef USE_POSTGRESQL
	if (active_txn_ != nullptr) {
		return;
	}
	auto* conn = static_cast<pqxx::connection*>(connection_);
	for (const auto& name : prepared_cache_->pending_deallocations) {
		try {
			conn->unprepare(name.c_str());
		} catch (...) {
			// Statement may already be deallocated or connection closed; ignore.
		}
	}
	prepared_cache_->pending_deallocations.clear();
#elif defined(HAVE_LIBPQ)
	if (in_transaction_) {
		return;
	}
	auto* pg_conn = static_cast<PGconn*>(connection_);
	for (const auto& name : prepared_cache_->pending_deallocations) {
		const std::string sql = "DEALLOCATE \"" + name + "\"";
		PGresult* res = PQexec(pg_conn, sql.c_str());
		if (res != nullptr) {
			PQclear(res);
		}
	}
	prepared_cache_->pending_deallocations.clear();
#endif
}

std::string postgresql_backend::prepare_or_get_statement(const std::string& query)
{
	if (!prepared_cache_) {
		prepared_cache_.reset(new prepared_cache());
	}

	auto it = prepared_cache_->map.find(query);
	if (it != prepared_cache_->map.end()) {
		prepared_cache_->lru.splice(prepared_cache_->lru.begin(), prepared_cache_->lru, it->second);
		return it->second->second;
	}

	if (prepared_cache_->lru.size() >= kPgPreparedCacheCapacity) {
		auto last = std::prev(prepared_cache_->lru.end());
		prepared_cache_->pending_deallocations.push_back(std::move(last->second));
		prepared_cache_->map.erase(last->first);
		prepared_cache_->lru.erase(last);
		flush_pending_deallocations();
	}

	std::string stmt_name = "db_ps_";
	detail::append_uint64(stmt_name, ++prepared_cache_->next_stmt_id);

#ifdef USE_POSTGRESQL
	auto* conn = static_cast<pqxx::connection*>(connection_);
	conn->prepare(stmt_name.c_str(), query.c_str());
#elif defined(HAVE_LIBPQ)
	auto* pg_conn = static_cast<PGconn*>(connection_);
	PGresult* prep = PQprepare(pg_conn, stmt_name.c_str(), query.c_str(), 0, nullptr);
	if (prep == nullptr || PQresultStatus(prep) != PGRES_COMMAND_OK) {
		last_error_ = prep != nullptr ? PQerrorMessage(pg_conn) : "PostgreSQL prepare failed";
		if (prep != nullptr) {
			PQclear(prep);
		}
		return {};
	}
	PQclear(prep);
#endif

	prepared_cache_->lru.emplace_front(query, stmt_name);
	prepared_cache_->map.emplace(prepared_cache_->lru.front().first, prepared_cache_->lru.begin());
	return stmt_name;
}

kcenon::common::VoidResult postgresql_backend::do_initialize(const core::connection_config& config)
{
	connection_config_ = config;
	std::string conn_str = build_connection_string(config);

	if (prepared_cache_) {
		prepared_cache_->clear();
	} else {
		prepared_cache_.reset(new prepared_cache());
	}

#ifdef USE_POSTGRESQL
	try {
		auto conn = std::make_unique<pqxx::connection>(conn_str);
		if (conn->is_open()) {
			connection_ = conn.release();
			last_error_.clear();
			return kcenon::common::ok();
		}
	} catch (const std::exception& e) {
		last_error_ = std::string("Connection error: ") + sanitize_error(e.what());
		logger_.error("do_initialize", last_error_);
	}
#elif defined(HAVE_LIBPQ)
	try {
		connection_ = PQconnectdb(conn_str.c_str());
		if (PQstatus(static_cast<PGconn*>(connection_)) == CONNECTION_OK) {
			last_error_.clear();
			return kcenon::common::ok();
		}
		last_error_ = sanitize_error(PQerrorMessage(static_cast<PGconn*>(connection_)));
		PQfinish(static_cast<PGconn*>(connection_));
		connection_ = nullptr;
	} catch (const std::exception& e) {
		if (connection_) {
			PQfinish(static_cast<PGconn*>(connection_));
			connection_ = nullptr;
		}
		last_error_ = std::string("Connection error: ") + sanitize_error(e.what());
		logger_.error("do_initialize", last_error_);
	}
#else
	logger_.warning("PostgreSQL support not compiled. Connection: " + build_safe_connection_string(config));
	// Mock mode for testing without PostgreSQL
	last_error_.clear();
	return kcenon::common::ok();
#endif

	if (last_error_.empty()) {
		last_error_ = "Failed to connect to PostgreSQL server";
	}
	return kcenon::common::error_info{
		static_cast<int>(database::error_code::connection_failed),
		last_error_,
		"postgresql_backend"
	};
}

kcenon::common::VoidResult postgresql_backend::do_shutdown()
{
	// Rollback any active transaction before disconnecting
	if (in_transaction_) {
		rollback_transaction();
	}

	if (prepared_cache_) {
		prepared_cache_->clear();
	}

#ifdef USE_POSTGRESQL
	// Safety: if rollback_transaction() couldn't reach the connection for
	// any reason, drop the active pqxx::work* here before the connection
	// underneath it is deleted.
	if (active_txn_ != nullptr) {
		try {
			auto* txn = static_cast<pqxx::work*>(active_txn_);
			txn->abort();
			delete txn;
		} catch (...) {
			// Swallow — the connection teardown below is the recovery path.
		}
		active_txn_ = nullptr;
		in_transaction_ = false;
	}

	try {
		delete static_cast<pqxx::connection*>(connection_);
		connection_ = nullptr;
		last_error_.clear();
		return kcenon::common::ok();
	} catch (const std::exception& e) {
		last_error_ = std::string("Disconnect error: ") + e.what();
		logger_.error("do_shutdown", last_error_);
	}
#elif defined(HAVE_LIBPQ)
	try {
		PQfinish(static_cast<PGconn*>(connection_));
		connection_ = nullptr;
		last_error_.clear();
		return kcenon::common::ok();
	} catch (const std::exception& e) {
		last_error_ = std::string("Disconnect error: ") + e.what();
		logger_.error("do_shutdown", last_error_);
	}
#else
	connection_ = nullptr;
	last_error_.clear();
	return kcenon::common::ok();
#endif

	return kcenon::common::error_info{
		static_cast<int>(database::error_code::connection_failed),
		last_error_,
		"postgresql_backend"
	};
}


unsigned int postgresql_backend::execute_modification_query(const std::string& query_string)
{
#ifdef USE_POSTGRESQL
	if (!connection_) return 0;
	try {
		pqxx::connection* conn = static_cast<pqxx::connection*>(connection_);
		pqxx::result result;
		if (active_txn_ != nullptr) {
			result = static_cast<pqxx::work*>(active_txn_)->exec(query_string);
		} else {
			pqxx::nontransaction ntx(*conn);
			result = ntx.exec(query_string);
		}
		last_error_.clear();
		return static_cast<unsigned int>(result.affected_rows());
	} catch (const std::exception& e) {
		last_error_ = std::string("Modification query error: ") + e.what();
		logger_.error("execute_modification_query", last_error_);
	}
#elif defined(HAVE_LIBPQ)
	if (!connection_) return 0;
	try {
		PGresult* result = PQexec(static_cast<PGconn*>(connection_), query_string.c_str());
		if (PQresultStatus(result) != PGRES_COMMAND_OK) {
			last_error_ = PQerrorMessage(static_cast<PGconn*>(connection_));
			PQclear(result);
			return 0;
		}
		const char* affected_rows = PQcmdTuples(result);
		unsigned int count = 0;
		if (affected_rows && *affected_rows) {
			uint64_t parsed = 0;
			if (detail::fast_parse_uint64(affected_rows, parsed)) {
				count = static_cast<unsigned int>(parsed);
			} else {
				count = static_cast<unsigned int>(std::stoul(affected_rows));
			}
		}
		PQclear(result);
		last_error_.clear();
		return count;
	} catch (const std::exception& e) {
		last_error_ = std::string("Modification query error: ") + e.what();
		logger_.error("execute_modification_query", last_error_);
	}
#else
	logger_.warning("PostgreSQL support not compiled. Modification query: " + query_string.substr(0, 20) + "...");
	last_error_.clear();
	return 1; // Mock: return 1 affected row
#endif
	return 0;
}



kcenon::common::Result<core::database_result> postgresql_backend::select_query(const std::string& query_string)
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"postgresql_backend"
		};
	}

	core::database_result result;

#ifdef USE_POSTGRESQL
	if (!connection_) {
		last_error_ = "No active connection";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::connection_failed),
			last_error_,
			"postgresql_backend"
		};
	}
	try {
		pqxx::connection* conn = static_cast<pqxx::connection*>(connection_);
		pqxx::result pqxx_result;
		if (active_txn_ != nullptr) {
			pqxx_result = static_cast<pqxx::work*>(active_txn_)->exec(query_string);
		} else {
			pqxx::nontransaction ntx(*conn);
			pqxx_result = ntx.exec(query_string);
		}

		detail::materialize_pqxx_result(pqxx_result, result);
	} catch (const std::exception& e) {
		last_error_ = std::string("Select query error: ") + e.what();
		logger_.error("select_query", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	}
#elif defined(HAVE_LIBPQ)
	if (!connection_) {
		last_error_ = "No active connection";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::connection_failed),
			last_error_,
			"postgresql_backend"
		};
	}
	try {
		PGresult* pg_result = PQexec(static_cast<PGconn*>(connection_), query_string.c_str());
		if (PQresultStatus(pg_result) != PGRES_TUPLES_OK) {
			last_error_ = PQerrorMessage(static_cast<PGconn*>(connection_));
			PQclear(pg_result);
			return kcenon::common::error_info{
				static_cast<int>(database::error_code::query_failed),
				last_error_,
				"postgresql_backend"
			};
		}

		detail::materialize_libpq_result(pg_result, result);
		PQclear(pg_result);
	} catch (const std::exception& e) {
		last_error_ = std::string("Select query error: ") + e.what();
		logger_.error("select_query", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	}
#else
	logger_.warning("PostgreSQL support not compiled. Select query: " + query_string.substr(0, 20) + "...");
	// Return mock data for testing
	if (query_string.find("SELECT") != std::string::npos) {
		core::database_row mock_row;
		mock_row["id"] = int64_t(1);
		mock_row["name"] = std::string("mock_data");
		mock_row["active"] = true;
		result.push_back(mock_row);
	}
#endif

	last_error_.clear();
	return result;
}

kcenon::common::VoidResult postgresql_backend::execute_query(const std::string& query_string)
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"postgresql_backend"
		};
	}

#ifdef USE_POSTGRESQL
	try {
		if (!connection_) {
			last_error_ = "No active PostgreSQL connection";
			logger_.error("execute_query", last_error_);
			return kcenon::common::error_info{
				static_cast<int>(database::error_code::connection_failed),
				last_error_,
				"postgresql_backend"
			};
		}

		auto* conn = static_cast<pqxx::connection*>(connection_);

		// Route through a persistent pqxx::work when a multi-statement txn
		// is open, so BEGIN / INSERT / COMMIT issued as separate
		// execute_query calls compose into a single transaction. Without
		// this, each call would open-and-commit its own pqxx::work,
		// silently auto-committing every statement and breaking
		// ROLLBACK / SAVEPOINT / isolation semantics (#572).
		if (active_txn_ != nullptr) {
			auto* txn = static_cast<pqxx::work*>(active_txn_);
			if (query_starts_with(query_string, "COMMIT") ||
			    query_starts_with(query_string, "END")) {
				txn->commit();
				delete txn;
				active_txn_ = nullptr;
				in_transaction_ = false;
				flush_pending_deallocations();
			} else if (query_starts_with(query_string, "ROLLBACK") &&
			           !query_starts_with(query_string, "ROLLBACK TO")) {
				txn->abort();
				delete txn;
				active_txn_ = nullptr;
				in_transaction_ = false;
				flush_pending_deallocations();
			} else {
				// SAVEPOINT, RELEASE SAVEPOINT, ROLLBACK TO SAVEPOINT,
				// and all DML execute within the active txn.
				txn->exec(query_string);
			}
		} else {
			if (query_starts_with(query_string, "BEGIN") ||
			    query_starts_with(query_string, "START")) {
				// Open a persistent txn. pqxx::work's ctor issues BEGIN
				// internally, so we do not forward the BEGIN query text.
				active_txn_ = new pqxx::work{*conn};
				in_transaction_ = true;
			} else {
				// Standalone auto-commit query: use nontransaction (1 RTT).
				pqxx::nontransaction ntx{*conn};
				ntx.exec(query_string);
			}
		}

		last_error_.clear();
		return kcenon::common::ok();
	} catch (const std::exception& e) {
		// If the active txn is now in a poisoned state (pqxx throws on
		// committed-or-aborted work, or on a failed exec), drop it so the
		// next BEGIN can open a fresh one.
		if (active_txn_ != nullptr) {
			try {
				delete static_cast<pqxx::work*>(active_txn_);
			} catch (...) {
				// Swallow secondary teardown error; we report the primary.
			}
			active_txn_ = nullptr;
			in_transaction_ = false;
		}
		last_error_ = std::string("Execute error: ") + e.what();
		logger_.error("execute_query", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	}
#elif defined(HAVE_LIBPQ)
	if (!connection_) {
		last_error_ = "No active PostgreSQL connection";
		logger_.error("execute_query", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::connection_failed),
			last_error_,
			"postgresql_backend"
		};
	}

	PGresult* result = PQexec(static_cast<PGconn*>(connection_), query_string.c_str());
	if (result == nullptr) {
		last_error_ = "PostgreSQL execute failed";
		logger_.error("execute_query", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	}

	ExecStatusType status = PQresultStatus(result);
	bool success = (status == PGRES_COMMAND_OK) || (status == PGRES_TUPLES_OK);

	if (!success) {
		last_error_ = PQerrorMessage(static_cast<PGconn*>(connection_));
		logger_.error("execute_query", last_error_);
		PQclear(result);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	}

	PQclear(result);
	last_error_.clear();
	return kcenon::common::ok();
#else
	// Mock execution
	logger_.info("PostgreSQL support not compiled. Mock execute: " + query_string);
	last_error_.clear();
	return kcenon::common::ok();
#endif
}

kcenon::common::Result<core::database_result> postgresql_backend::select_prepared(
	const std::string& query,
	const std::vector<core::database_value>& params)
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"postgresql_backend"
		};
	}

	core::database_result result;

#ifdef USE_POSTGRESQL
	if (!connection_) {
		last_error_ = "No active connection";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::connection_failed),
			last_error_,
			"postgresql_backend"
		};
	}
	try {
		pqxx::connection* conn = static_cast<pqxx::connection*>(connection_);
		if (active_txn_ == nullptr) {
			flush_pending_deallocations();
		}

		const std::string stmt_name = prepare_or_get_statement(query);

		pqxx::params pq_params;
		build_pqxx_params(params, pq_params);

		pqxx::result pqxx_result;
		if (active_txn_ != nullptr) {
			pqxx_result = static_cast<pqxx::work*>(active_txn_)->exec_prepared(
				stmt_name.c_str(), pq_params);
		} else {
			pqxx::nontransaction ntx(*conn);
			pqxx_result = ntx.exec_prepared(stmt_name.c_str(), pq_params);
		}

		detail::materialize_pqxx_result(pqxx_result, result);
	} catch (const pqxx::sql_error& e) {
		if (prepared_cache_ && e.sqlstate() == "26000") {
			prepared_cache_->evict(query);
		}
		last_error_ = std::string("Select prepared error: ") + e.what();
		logger_.error("select_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	} catch (const std::exception& e) {
		last_error_ = std::string("Select prepared error: ") + e.what();
		logger_.error("select_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	}
#elif defined(HAVE_LIBPQ)
	if (!connection_) {
		last_error_ = "No active connection";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::connection_failed),
			last_error_,
			"postgresql_backend"
		};
	}
	try {
		if (!in_transaction_) {
			flush_pending_deallocations();
		}
		const std::string stmt_name = prepare_or_get_statement(query);
		if (stmt_name.empty()) {
			logger_.error("select_prepared", last_error_);
			return kcenon::common::error_info{
				static_cast<int>(database::error_code::query_failed),
				last_error_,
				"postgresql_backend"
			};
		}

		std::vector<std::string> param_strings;
		std::vector<const char*> param_values;
		build_libpq_params(params, param_strings, param_values);

		PGresult* pg_result = PQexecPrepared(
			static_cast<PGconn*>(connection_),
			stmt_name.c_str(),
			static_cast<int>(params.size()),
			param_values.data(),
			nullptr,
			nullptr,
			0
		);

		if (pg_result == nullptr || PQresultStatus(pg_result) != PGRES_TUPLES_OK) {
			if (pg_result != nullptr) {
				const char* sqlstate = PQresultErrorField(pg_result, PG_DIAG_SQLSTATE);
				if (prepared_cache_ && sqlstate != nullptr && std::strcmp(sqlstate, "26000") == 0) {
					prepared_cache_->evict(query);
				}
				last_error_ = PQerrorMessage(static_cast<PGconn*>(connection_));
				PQclear(pg_result);
			} else {
				last_error_ = PQerrorMessage(static_cast<PGconn*>(connection_));
			}
			return kcenon::common::error_info{
				static_cast<int>(database::error_code::query_failed),
				last_error_,
				"postgresql_backend"
			};
		}

		detail::materialize_libpq_result(pg_result, result);
		PQclear(pg_result);
	} catch (const std::exception& e) {
		last_error_ = std::string("Select prepared error: ") + e.what();
		logger_.error("select_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	}
#else
	// Fallback to string interpolation for mock mode
	return database_backend::select_prepared(query, params);
#endif

	last_error_.clear();
	return result;
}

kcenon::common::VoidResult postgresql_backend::execute_prepared(
	const std::string& query,
	const std::vector<core::database_value>& params)
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"postgresql_backend"
		};
	}

#ifdef USE_POSTGRESQL
	try {
		if (!connection_) {
			last_error_ = "No active PostgreSQL connection";
			logger_.error("execute_prepared", last_error_);
			return kcenon::common::error_info{
				static_cast<int>(database::error_code::connection_failed),
				last_error_,
				"postgresql_backend"
			};
		}

		pqxx::connection* conn = static_cast<pqxx::connection*>(connection_);
		if (active_txn_ == nullptr) {
			flush_pending_deallocations();
		}

		const std::string stmt_name = prepare_or_get_statement(query);

		pqxx::params pq_params;
		build_pqxx_params(params, pq_params);

		if (active_txn_ != nullptr) {
			static_cast<pqxx::work*>(active_txn_)->exec_prepared(
				stmt_name.c_str(), pq_params);
		} else {
			pqxx::nontransaction ntx(*conn);
			ntx.exec_prepared(stmt_name.c_str(), pq_params);
		}
		last_error_.clear();
		return kcenon::common::ok();
	} catch (const pqxx::sql_error& e) {
		if (prepared_cache_ && e.sqlstate() == "26000") {
			prepared_cache_->evict(query);
		}
		last_error_ = std::string("Execute prepared error: ") + e.what();
		logger_.error("execute_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	} catch (const std::exception& e) {
		last_error_ = std::string("Execute prepared error: ") + e.what();
		logger_.error("execute_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	}
#elif defined(HAVE_LIBPQ)
	if (!connection_) {
		last_error_ = "No active PostgreSQL connection";
		logger_.error("execute_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::connection_failed),
			last_error_,
			"postgresql_backend"
		};
	}

	if (!in_transaction_) {
		flush_pending_deallocations();
	}
	const std::string stmt_name = prepare_or_get_statement(query);
	if (stmt_name.empty()) {
		logger_.error("execute_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	}

	std::vector<std::string> param_strings;
	std::vector<const char*> param_values;
	build_libpq_params(params, param_strings, param_values);

	PGresult* pg_result = PQexecPrepared(
		static_cast<PGconn*>(connection_),
		stmt_name.c_str(),
		static_cast<int>(params.size()),
		param_values.data(),
		nullptr,
		nullptr,
		0
	);

	if (pg_result == nullptr) {
		last_error_ = "PostgreSQL execute prepared failed";
		logger_.error("execute_prepared", last_error_);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	}

	ExecStatusType status = PQresultStatus(pg_result);
	bool success = (status == PGRES_COMMAND_OK) || (status == PGRES_TUPLES_OK);

	if (!success) {
		const char* sqlstate = PQresultErrorField(pg_result, PG_DIAG_SQLSTATE);
		if (prepared_cache_ && sqlstate != nullptr && std::strcmp(sqlstate, "26000") == 0) {
			prepared_cache_->evict(query);
		}
		last_error_ = PQerrorMessage(static_cast<PGconn*>(connection_));
		logger_.error("execute_prepared", last_error_);
		PQclear(pg_result);
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::query_failed),
			last_error_,
			"postgresql_backend"
		};
	}

	PQclear(pg_result);
	last_error_.clear();
	return kcenon::common::ok();
#else
	return database_backend::execute_prepared(query, params);
#endif
}

kcenon::common::VoidResult postgresql_backend::begin_transaction()
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"postgresql_backend"
		};
	}

	if (in_transaction_) {
		last_error_ = "Transaction already active";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"postgresql_backend"
		};
	}

	auto result = execute_query("BEGIN");
	if (result.is_err()) {
		return result;
	}

	in_transaction_ = true;
	last_error_.clear();
	return kcenon::common::ok();
}

kcenon::common::VoidResult postgresql_backend::commit_transaction()
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"postgresql_backend"
		};
	}

	if (!in_transaction_) {
		last_error_ = "No active transaction";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"postgresql_backend"
		};
	}

	auto result = execute_query("COMMIT");
	if (result.is_err()) {
		return result;
	}

	in_transaction_ = false;
	flush_pending_deallocations();
	last_error_.clear();
	return kcenon::common::ok();
}

kcenon::common::VoidResult postgresql_backend::rollback_transaction()
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"postgresql_backend"
		};
	}

	if (!in_transaction_) {
		// Not an error - already rolled back or never started
		return kcenon::common::ok();
	}

	auto result = execute_query("ROLLBACK");
	in_transaction_ = false; // Force state reset even on error
	flush_pending_deallocations();

	if (result.is_err()) {
		return result;
	}

	last_error_.clear();
	return kcenon::common::ok();
}

kcenon::common::Result<uint64_t> postgresql_backend::execute_batch(
	const std::vector<std::string>& queries)
{
	if (!is_initialized()) {
		last_error_ = "Backend not initialized";
		return kcenon::common::error_info{
			static_cast<int>(database::error_code::invalid_state),
			last_error_,
			"postgresql_backend"
		};
	}

	if (queries.empty()) {
		return static_cast<uint64_t>(0);
	}

	// Use existing transaction API for atomicity
	auto begin_result = begin_transaction();
	if (begin_result.is_err()) {
		return kcenon::common::error_info{
			begin_result.error().code,
			"Batch begin failed: " + begin_result.error().message,
			"postgresql_backend"
		};
	}

	uint64_t total_affected = 0;
	for (size_t i = 0; i < queries.size(); ++i) {
		unsigned int affected = execute_modification_query(queries[i]);
		if (!last_error_.empty()) {
			std::string batch_error = "Batch query " + std::to_string(i) +
				" failed: " + last_error_;
			rollback_transaction();
			last_error_ = batch_error;
			return kcenon::common::error_info{
				static_cast<int>(database::error_code::query_failed),
				last_error_,
				"postgresql_backend"
			};
		}
		total_affected += affected;
	}

	auto commit_result = commit_transaction();
	if (commit_result.is_err()) {
		return kcenon::common::error_info{
			commit_result.error().code,
			"Batch commit failed: " + commit_result.error().message,
			"postgresql_backend"
		};
	}

	last_error_.clear();
	return total_affected;
}

bool postgresql_backend::in_transaction() const
{
	return in_transaction_;
}

std::string postgresql_backend::last_error() const
{
	return last_error_;
}

std::map<std::string, std::string> postgresql_backend::connection_info() const
{
	std::map<std::string, std::string> info;
	info["backend"] = "postgresql";
	info["host"] = connection_config_.host;
	info["port"] = std::to_string(connection_config_.port);
	info["database"] = connection_config_.database;
	info["username"] = connection_config_.username;
	info["initialized"] = initialized_ ? "true" : "false";
	info["in_transaction"] = in_transaction_ ? "true" : "false";
	return info;
}

std::string postgresql_backend::build_connection_string(const core::connection_config& config) const
{
	std::ostringstream oss;

	if (!config.host.empty()) {
		oss << "host=" << config.host << " ";
	}

	if (config.port > 0) {
		oss << "port=" << config.port << " ";
	}

	if (!config.database.empty()) {
		oss << "dbname=" << config.database << " ";
	}

	if (!config.username.empty()) {
		oss << "user=" << config.username << " ";
	}

	if (!config.password.empty()) {
		oss << "password=" << config.password << " ";
	}

	// Append any additional options
	for (const auto& [key, value] : config.options) {
		oss << key << "=" << value << " ";
	}

	return oss.str();
}

std::string postgresql_backend::build_safe_connection_string(const core::connection_config& config) const
{
	std::ostringstream oss;

	if (!config.host.empty()) {
		oss << "host=" << config.host << " ";
	}

	if (config.port > 0) {
		oss << "port=" << config.port << " ";
	}

	if (!config.database.empty()) {
		oss << "dbname=" << config.database << " ";
	}

	if (!config.username.empty()) {
		oss << "user=" << config.username << " ";
	}

	if (!config.password.empty()) {
		oss << "password=*** ";
	}

	for (const auto& [key, value] : config.options) {
		oss << key << "=" << value << " ";
	}

	return oss.str();
}

std::string postgresql_backend::sanitize_error(const std::string& error_message) const
{
	if (connection_config_.password.empty()) {
		return error_message;
	}

	std::string sanitized = error_message;
	std::string::size_type pos = 0;
	while ((pos = sanitized.find(connection_config_.password, pos)) != std::string::npos) {
		sanitized.replace(pos, connection_config_.password.length(), "***");
		pos += 3;
	}

	return sanitized;
}

} // namespace backends
} // namespace kcenon::database

// Auto-registration with backend_registry when PostgreSQL support is compiled in
#ifdef USE_POSTGRESQL
namespace {
	database::core::backend_registrar<database::backends::postgresql_backend> postgresql_registrar("postgresql");
}
#endif
