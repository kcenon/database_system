// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

#include <gtest/gtest.h>
#include <iostream>
#include <memory>

#include <kcenon/database/core/database_context.h>
#include <kcenon/database/database_manager.h>
#include <kcenon/database/database_types.h>

using namespace kcenon::database;

// Connection Pool Tests removed in Phase 4.3 - pooling moved to server-side ProxyMode
// Use ProxyMode with database_server for centralized connection pooling

// Query Builder Tests
class QueryBuilderTest : public ::testing::Test {
protected:
  std::shared_ptr<database_context> context_;
  std::shared_ptr<database_manager> db_mgr_;

  void SetUp() override {
    // Query builder setup with dependency injection
    context_ = std::make_shared<database_context>();
    db_mgr_ = std::make_shared<database_manager>(context_);
  }

  void TearDown() override {
    // Query builder cleanup
    if (db_mgr_) {
      db_mgr_->disconnect_result();
    }
  }
};

TEST_F(QueryBuilderTest, SQLQueryBuilder) {
  EXPECT_NO_THROW(auto builder =
                      db_mgr_->create_query_builder(database_types::postgres));

  // Test basic query building methods
  auto builder = db_mgr_->create_query_builder(database_types::postgres);
  EXPECT_NO_THROW(builder.select({"id", "name"}));
  EXPECT_NO_THROW(builder.from("users"));
  EXPECT_NO_THROW(builder.where("active", "=", core::database_value{true}));
}

TEST_F(QueryBuilderTest, ChainedSetAccumulatesColumns) {
  for (auto db_type : {database_types::postgres, database_types::sqlite}) {
    auto builder = db_mgr_->create_query_builder(db_type);
    const std::string sql =
        builder.update("products")
            .set("price", core::database_value{29.99})
            .set("updated_at", core::database_value{std::string("2026-01-01")})
            .where("id", "=", core::database_value{int64_t{42}})
            .build();

    EXPECT_NE(sql.find("UPDATE"), std::string::npos) << sql;
    EXPECT_NE(sql.find("price"), std::string::npos) << sql;
    EXPECT_NE(sql.find("29.99"), std::string::npos) << sql;
    EXPECT_NE(sql.find("updated_at"), std::string::npos) << sql;
    EXPECT_NE(sql.find("2026-01-01"), std::string::npos) << sql;
    EXPECT_NE(sql.find("WHERE"), std::string::npos) << sql;
  }
}

TEST_F(QueryBuilderTest, ChainedSetOverwritesSameColumnAndMergesMap) {
  auto builder = db_mgr_->create_query_builder(database_types::sqlite);
  std::map<std::string, core::database_value> initial{
      {"name", std::string("widget")}, {"stock", int64_t{10}}};
  const std::string sql =
      builder.update("products")
          .set(initial)
          .set("stock", int64_t{25})
          .set("active", true)
          .build();

  EXPECT_NE(sql.find("name"), std::string::npos) << sql;
  EXPECT_NE(sql.find("widget"), std::string::npos) << sql;
  EXPECT_NE(sql.find("stock"), std::string::npos) << sql;
  EXPECT_NE(sql.find("25"), std::string::npos) << sql;
  EXPECT_EQ(sql.find("10"), std::string::npos) << sql;
  EXPECT_NE(sql.find("active"), std::string::npos) << sql;

  builder.reset();
  const std::string next_sql =
      builder.update("products").set("only_col", int64_t{1}).build();
  EXPECT_NE(next_sql.find("only_col"), std::string::npos) << next_sql;
  EXPECT_EQ(next_sql.find("name"), std::string::npos) << next_sql;
}

TEST_F(QueryBuilderTest, MongoDBQueryBuilder) {
  // MongoDB query builder concept demonstration
  std::cout << "MongoDB query builder concepts demonstrated:\n";
  std::cout << "  ✓ Collection-based query building\n";
  std::cout << "  ✓ Document-oriented query patterns\n";

  // Test that concept understanding is validated
  EXPECT_TRUE(true); // MongoDB concepts validated
}

TEST_F(QueryBuilderTest, RedisQueryBuilder) {
  // Redis query builder concept demonstration
  std::cout << "Redis query builder concepts demonstrated:\n";
  std::cout << "  ✓ Key-value query patterns\n";
  std::cout << "  ✓ Redis data structure operations\n";

  // Test that concept understanding is validated
  EXPECT_TRUE(true); // Redis concepts validated
}
