// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

/**
 * @file mongodb_backend.h
 * @brief MongoDB database backend plugin implementation
 *
 * This file implements the database_backend interface for MongoDB,
 * directly using the MongoDB C++ driver without depending on the legacy mongodb_manager.
 *
 * Issue #286: Update backends to use database_backend only
 * Issue #328: Refactored to use backend_base template
 * - Implements database_backend interface via backend_base CRTP
 * - Registers with backend_registry for runtime selection
 * - Eliminates dependency on database_base-derived classes
 * - Uses Result-based error handling pattern
 */

#pragma once

#include <kcenon/database/core/backend_base.h>
#include <kcenon/database/core/backend_registry.h>

#include <memory>
#include <string>
#include <atomic>
#include <mutex>

namespace kcenon::database
{
namespace backends
{

/**
 * @class mongodb_backend
 * @brief MongoDB implementation of database_backend interface
 *
 * This class implements the database_backend interface for MongoDB via
 * backend_base CRTP template, using the MongoDB C++ driver.
 *
 * Design Pattern: Strategy pattern with CRTP
 * - Extends backend_base for common lifecycle management
 * - Uses mongocxx driver for database access
 * - Provides Result-based error handling
 * - Thread-safe with internal mutex
 *
 * Thread Safety:
 * - All operations are thread-safe via mutex
 * - Suitable for multi-threaded access
 *
 * Usage:
 * @code
 *   // Runtime selection via backend_registry
 *   auto backend = backend_registry::instance().create("mongodb");
 *
 *   core::connection_config config;
 *   config.host = "localhost";
 *   config.port = 27017;
 *   config.database = "mydb";
 *   config.username = "user";
 *   config.password = "pass";
 *
 *   if (auto result = backend->initialize(config); !result) {
 *       // Handle error
 *   }
 *
 *   auto rows = backend->select_query("users:{\"name\":\"John\"}");
 * @endcode
 */
class mongodb_backend
	: public core::backend_base<mongodb_backend, database_types::mongodb>
{
public:
	/**
	 * @brief Backend name for error messages
	 */
	static constexpr const char* backend_name() { return "mongodb_backend"; }

	/**
	 * @brief Default constructor
	 */
	mongodb_backend();

	/**
	 * @brief Destructor - ensures proper cleanup
	 */
	~mongodb_backend() noexcept override;

	// database_backend interface implementation

	kcenon::common::Result<core::database_result> select_query(const std::string& query_string) override;

	kcenon::common::VoidResult execute_query(const std::string& query_string) override;

	kcenon::common::VoidResult begin_transaction() override;

	kcenon::common::VoidResult commit_transaction() override;

	kcenon::common::VoidResult rollback_transaction() override;

	bool in_transaction() const override;

	std::string last_error() const override;

	std::map<std::string, std::string> connection_info() const override;

protected:
	friend class core::backend_base<mongodb_backend, database_types::mongodb>;

	/**
	 * @brief Database-specific initialization logic
	 * @param config Connection configuration
	 * @return VoidResult::ok() on success, error on failure
	 */
	kcenon::common::VoidResult do_initialize(const core::connection_config& config);

	/**
	 * @brief Database-specific shutdown logic
	 * @return VoidResult::ok() on success, error on failure
	 */
	kcenon::common::VoidResult do_shutdown();

private:
	/**
	 * @brief Convert connection_config to MongoDB connection URI
	 * @param config Structured connection configuration
	 * @return Connection URI for MongoDB C++ driver
	 *
	 * Format: "mongodb://username:password@host:port/database"
	 */
	std::string build_connection_uri(const core::connection_config& config) const;

	/**
	 * @brief Parse query string format
	 * @param query_string Query string in format "collection:filter:update"
	 * @param collection Output collection name
	 * @param filter Output filter JSON
	 * @param update Output update JSON (optional)
	 * @return true if parsing succeeded
	 */
	bool parse_query_string(const std::string& query_string,
							std::string& collection,
							std::string& filter,
							std::string& update) const;

	void* client_{nullptr};                      ///< MongoDB client (mongocxx::client*)
	void* database_{nullptr};                    ///< MongoDB database (mongocxx::database*)
	std::string db_name_;                        ///< Database name
	std::atomic<bool> in_transaction_{false};    ///< Transaction state
	mutable std::string last_error_;             ///< Last error message
	core::connection_config connection_config_;  ///< Cached connection config
	mutable std::mutex mongo_mutex_;             ///< Mutex for thread safety
};

} // namespace backends
} // namespace kcenon::database
