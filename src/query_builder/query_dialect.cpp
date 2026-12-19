// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

#include <kcenon/database/query_dialect.h>
#include <kcenon/database/query_builder.h>
#include "core/numeric_utils.h"

#include <stdexcept>

namespace kcenon::database
{
	std::unique_ptr<query_dialect> create_dialect(database_types type)
	{
		switch (type) {
			case database_types::postgres:
			case database_types::sqlite:
				return std::make_unique<detail::sql_dialect>(type);
#ifdef USE_MONGODB
			case database_types::mongodb:
				return std::make_unique<detail::mongodb_dialect>();
#endif
#ifdef USE_REDIS
			case database_types::redis:
				return std::make_unique<detail::redis_dialect>();
#endif
			default:
				throw std::invalid_argument("Unsupported database type");
		}
	}

	namespace detail
	{
		// sql_dialect implementation
		sql_dialect::sql_dialect(database_types db_type)
			: db_type_(db_type)
			, type_(query_type::none)
			, limit_count_(0)
			, offset_count_(0)
		{
		}

		void sql_dialect::set_query_type(query_type type)
		{
			type_ = type;
		}

		query_dialect::query_type sql_dialect::get_query_type() const
		{
			return type_;
		}

		void sql_dialect::set_select_columns(const std::vector<std::string>& columns)
		{
			type_ = query_type::select;
			select_columns_ = columns;
		}

		void sql_dialect::set_from_table(const std::string& table)
		{
			from_table_ = table;
		}

		void sql_dialect::add_where_condition(const query_condition& condition)
		{
			where_conditions_.push_back(condition);
		}

		void sql_dialect::add_where_condition(const std::string& field, const std::string& op, const core::database_value& value)
		{
			where_conditions_.emplace_back(field, op, value);
		}

		void sql_dialect::add_join(const std::string& table, const std::string& condition, join_type type)
		{
			const std::string join_str = join_type_to_string(type);
			std::string out;
			out.reserve(join_str.size() + 6 + table.size() + 4 + condition.size());
			out += join_str;
			out += " JOIN ";
			out += table;
			out += " ON ";
			out += condition;
			joins_.push_back(std::move(out));
		}

		void sql_dialect::set_group_by(const std::vector<std::string>& columns)
		{
			group_by_columns_ = columns;
		}

		void sql_dialect::set_having(const std::string& condition)
		{
			having_clause_ = condition;
		}

		void sql_dialect::add_order_by(const std::string& column, sort_order order)
		{
			std::string out;
			out.reserve(column.size() + 5);
			out += column;
			out += (order == sort_order::asc ? " ASC" : " DESC");
			order_by_clauses_.push_back(std::move(out));
		}

		void sql_dialect::set_limit(size_t count)
		{
			limit_count_ = count;
		}

		void sql_dialect::set_offset(size_t count)
		{
			offset_count_ = count;
		}

		void sql_dialect::set_insert_table(const std::string& table)
		{
			type_ = query_type::insert;
			target_table_ = table;
		}

		void sql_dialect::set_insert_data(const std::map<std::string, core::database_value>& data)
		{
			set_data_ = data;
		}

		void sql_dialect::set_insert_rows(const std::vector<std::map<std::string, core::database_value>>& rows)
		{
			insert_rows_ = rows;
		}

		void sql_dialect::set_update_table(const std::string& table)
		{
			type_ = query_type::update;
			target_table_ = table;
		}

		void sql_dialect::set_update_data(const std::map<std::string, core::database_value>& data)
		{
			for (const auto& [field, value] : data) {
				set_data_[field] = value;
			}
		}

		void sql_dialect::set_update_value(const std::string& field, const core::database_value& value)
		{
			set_data_.insert_or_assign(field, value);
		}

		void sql_dialect::set_delete_table(const std::string& table)
		{
			type_ = query_type::delete_query;
			target_table_ = table;
		}

		void sql_dialect::set_collection(const std::string& /*name*/)
		{
			// No-op for SQL
		}

		void sql_dialect::set_key(const std::string& /*key*/)
		{
			// No-op for SQL
		}

		std::string sql_dialect::build() const
		{
			std::string sql;
			const std::size_t estimated_size =
				64 + select_columns_.size() * 16 + where_conditions_.size() * 32 +
				joins_.size() * 48 + set_data_.size() * 32 + insert_rows_.size() * 48;
			sql.reserve(estimated_size);

			switch (type_) {
				case query_type::select:
					sql += "SELECT ";
					if (select_columns_.empty()) {
						sql.push_back('*');
					} else {
						for (size_t i = 0; i < select_columns_.size(); ++i) {
							if (i > 0) sql.append(", ", 2);
							append_identifier(sql, select_columns_[i]);
						}
					}
					if (!from_table_.empty()) {
						sql.append(" FROM ", 6);
						append_identifier(sql, from_table_);
					}
					break;

				case query_type::insert:
					sql.append("INSERT INTO ", 12);
					append_identifier(sql, target_table_);
					if (!insert_rows_.empty()) {
						const auto& first_row = insert_rows_[0];
						sql.append(" (", 2);
						bool first = true;
						for (const auto& pair : first_row) {
							if (!first) sql.append(", ", 2);
							append_identifier(sql, pair.first);
							first = false;
						}
						sql.append(") VALUES ", 9);
						for (size_t i = 0; i < insert_rows_.size(); ++i) {
							if (i > 0) sql.append(", ", 2);
							sql.push_back('(');
							bool first_val = true;
							for (const auto& pair : insert_rows_[i]) {
								if (!first_val) sql.append(", ", 2);
								append_value(sql, pair.second);
								first_val = false;
							}
							sql.push_back(')');
						}
					} else if (!set_data_.empty()) {
						sql.append(" (", 2);
						bool first = true;
						for (const auto& pair : set_data_) {
							if (!first) sql.append(", ", 2);
							append_identifier(sql, pair.first);
							first = false;
						}
						sql.append(") VALUES (", 10);
						first = true;
						for (const auto& pair : set_data_) {
							if (!first) sql.append(", ", 2);
							append_value(sql, pair.second);
							first = false;
						}
						sql.push_back(')');
					}
					break;

				case query_type::update:
					sql.append("UPDATE ", 7);
					append_identifier(sql, target_table_);
					sql.append(" SET ", 5);
					{
						bool first = true;
						for (const auto& pair : set_data_) {
							if (!first) sql.append(", ", 2);
							append_identifier(sql, pair.first);
							sql.append(" = ", 3);
							append_value(sql, pair.second);
							first = false;
						}
					}
					break;

				case query_type::delete_query:
					sql.append("DELETE FROM ", 12);
					append_identifier(sql, target_table_);
					break;

				default:
					throw std::runtime_error("Invalid query type");
			}

			// Add JOINs
			for (const auto& join : joins_) {
				sql.push_back(' ');
				sql += join;
			}

			// Add WHERE clause
			if (!where_conditions_.empty()) {
				sql.append(" WHERE ", 7);
				for (size_t i = 0; i < where_conditions_.size(); ++i) {
					if (i > 0) sql.append(" AND ", 5);
					where_conditions_[i].append_sql(sql);
				}
			}

			// Add GROUP BY
			if (!group_by_columns_.empty()) {
				sql.append(" GROUP BY ", 10);
				for (size_t i = 0; i < group_by_columns_.size(); ++i) {
					if (i > 0) sql.append(", ", 2);
					append_identifier(sql, group_by_columns_[i]);
				}
			}

			// Add HAVING
			if (!having_clause_.empty()) {
				sql.append(" HAVING ", 8);
				sql += having_clause_;
			}

			// Add ORDER BY
			if (!order_by_clauses_.empty()) {
				sql.append(" ORDER BY ", 10);
				for (size_t i = 0; i < order_by_clauses_.size(); ++i) {
					if (i > 0) sql.append(", ", 2);
					sql += order_by_clauses_[i];
				}
			}

			// Add LIMIT and OFFSET
			if (limit_count_ > 0) {
				sql.append(" LIMIT ", 7);
				append_uint64(sql, static_cast<uint64_t>(limit_count_));
			}
			if (offset_count_ > 0) {
				sql.append(" OFFSET ", 8);
				append_uint64(sql, static_cast<uint64_t>(offset_count_));
			}

			return sql;
		}

		void sql_dialect::reset()
		{
			type_ = query_type::none;
			select_columns_.clear();
			from_table_.clear();
			where_conditions_.clear();
			joins_.clear();
			group_by_columns_.clear();
			having_clause_.clear();
			order_by_clauses_.clear();
			limit_count_ = 0;
			offset_count_ = 0;
			target_table_.clear();
			set_data_.clear();
			insert_rows_.clear();
		}

		database_types sql_dialect::get_database_type() const
		{
			return db_type_;
		}

		void sql_dialect::append_identifier(std::string& out, const std::string& identifier) const
		{
			switch (db_type_) {
				case database_types::postgres:
					out.reserve(out.size() + identifier.size() + 2);
					out.push_back('"');
					out += identifier;
					out.push_back('"');
					break;
				case database_types::sqlite:
					out.reserve(out.size() + identifier.size() + 2);
					out.push_back('[');
					out += identifier;
					out.push_back(']');
					break;
				default:
					out += identifier;
					break;
			}
		}

		std::string sql_dialect::escape_identifier(const std::string& identifier) const
		{
			std::string out;
			append_identifier(out, identifier);
			return out;
		}

		void sql_dialect::append_value(std::string& out, const core::database_value& value) const
		{
			std::visit([&out](const auto& val) {
				using T = std::decay_t<decltype(val)>;
				if constexpr (std::is_same_v<T, std::string>) {
					append_quoted_sql_string(out, val);
				} else if constexpr (std::is_same_v<T, int64_t>) {
					append_int64(out, val);
				} else if constexpr (std::is_same_v<T, double>) {
					append_double(out, val);
				} else if constexpr (std::is_same_v<T, bool>) {
					out += (val ? "TRUE" : "FALSE");
				} else if constexpr (std::is_same_v<T, std::monostate> || std::is_same_v<T, std::nullptr_t>) {
					out.append("NULL", 4);
				}
			}, value);
		}

		std::string sql_dialect::format_value(const core::database_value& value) const
		{
			std::string out;
			append_value(out, value);
			return out;
		}

		std::string sql_dialect::join_type_to_string(join_type type) const
		{
			switch (type) {
				case join_type::inner: return "INNER";
				case join_type::left: return "LEFT";
				case join_type::right: return "RIGHT";
				case join_type::full_outer: return "FULL OUTER";
				case join_type::cross: return "CROSS";
				default: return "INNER";
			}
		}

#ifdef USE_MONGODB
		// mongodb_dialect implementation
		mongodb_dialect::mongodb_dialect()
			: op_type_(operation_type::none)
			, limit_count_(0)
			, skip_count_(0)
		{
		}

		void mongodb_dialect::set_query_type(query_type type)
		{
			switch (type) {
				case query_type::select:
					op_type_ = operation_type::find;
					break;
				case query_type::insert:
					op_type_ = operation_type::insert;
					break;
				case query_type::update:
					op_type_ = operation_type::update;
					break;
				case query_type::delete_query:
					op_type_ = operation_type::delete_op;
					break;
				default:
					op_type_ = operation_type::none;
					break;
			}
		}

		query_dialect::query_type mongodb_dialect::get_query_type() const
		{
			switch (op_type_) {
				case operation_type::find:
					return query_type::select;
				case operation_type::insert:
					return query_type::insert;
				case operation_type::update:
					return query_type::update;
				case operation_type::delete_op:
					return query_type::delete_query;
				default:
					return query_type::none;
			}
		}

		void mongodb_dialect::set_select_columns(const std::vector<std::string>& columns)
		{
			op_type_ = operation_type::find;
			projection_.clear();
			for (const auto& field : columns) {
				projection_[field] = core::database_value{int64_t(1)};
			}
		}

		void mongodb_dialect::set_from_table(const std::string& table)
		{
			collection_name_ = table;
		}

		void mongodb_dialect::add_where_condition(const query_condition& /*condition*/)
		{
			// MongoDB uses filter_ directly
		}

		void mongodb_dialect::add_where_condition(const std::string& field, const std::string& op, const core::database_value& value)
		{
			if (op == "=") {
				filter_[field] = value;
			} else {
				// For other operators, we need to build a nested structure
				// This is a simplified implementation
				filter_[field] = value;
			}
		}

		void mongodb_dialect::add_join(const std::string& /*table*/, const std::string& /*condition*/, join_type /*type*/)
		{
			// MongoDB doesn't support JOINs in the same way as SQL
			// Use aggregation pipeline with $lookup instead
		}

		void mongodb_dialect::set_group_by(const std::vector<std::string>& /*columns*/)
		{
			// Use aggregation pipeline with $group
			op_type_ = operation_type::aggregate;
		}

		void mongodb_dialect::set_having(const std::string& /*condition*/)
		{
			// Part of aggregation pipeline
		}

		void mongodb_dialect::add_order_by(const std::string& column, sort_order order)
		{
			sort_spec_[column] = (order == sort_order::asc) ? 1 : -1;
		}

		void mongodb_dialect::set_limit(size_t count)
		{
			limit_count_ = count;
		}

		void mongodb_dialect::set_offset(size_t count)
		{
			skip_count_ = count;
		}

		void mongodb_dialect::set_insert_table(const std::string& table)
		{
			op_type_ = operation_type::insert;
			collection_name_ = table;
		}

		void mongodb_dialect::set_insert_data(const std::map<std::string, core::database_value>& data)
		{
			op_type_ = operation_type::insert;
			document_ = data;
		}

		void mongodb_dialect::set_insert_rows(const std::vector<std::map<std::string, core::database_value>>& rows)
		{
			op_type_ = operation_type::insert;
			documents_ = rows;
		}

		void mongodb_dialect::set_update_table(const std::string& table)
		{
			op_type_ = operation_type::update;
			collection_name_ = table;
		}

		void mongodb_dialect::set_update_data(const std::map<std::string, core::database_value>& data)
		{
			op_type_ = operation_type::update;
			for (const auto& [field, value] : data) {
				update_spec_[field] = value;
			}
		}

		void mongodb_dialect::set_update_value(const std::string& field, const core::database_value& value)
		{
			op_type_ = operation_type::update;
			update_spec_.insert_or_assign(field, value);
		}

		void mongodb_dialect::set_delete_table(const std::string& table)
		{
			op_type_ = operation_type::delete_op;
			collection_name_ = table;
		}

		void mongodb_dialect::set_collection(const std::string& name)
		{
			collection_name_ = name;
		}

		void mongodb_dialect::set_key(const std::string& /*key*/)
		{
			// No-op for MongoDB
		}

		std::string mongodb_dialect::build() const
		{
			std::string out;
			out.reserve(128);

			switch (op_type_) {
				case operation_type::find:
					out.append("db.", 3);
					out += collection_name_;
					out.append(".find(", 6);
					append_json(out, filter_);
					if (!projection_.empty()) {
						out.append(", ", 2);
						append_json(out, projection_);
					}
					out.push_back(')');
					if (!sort_spec_.empty()) {
						out.append(".sort({", 7);
						bool first = true;
						for (const auto& pair : sort_spec_) {
							if (!first) out.append(", ", 2);
							out.push_back('"');
							out += pair.first;
							out.append("\": ", 3);
							append_int64(out, static_cast<int64_t>(pair.second));
							first = false;
						}
						out.append("})", 2);
					}
					if (skip_count_ > 0) {
						out.append(".skip(", 6);
						append_uint64(out, static_cast<uint64_t>(skip_count_));
						out.push_back(')');
					}
					if (limit_count_ > 0) {
						out.append(".limit(", 7);
						append_uint64(out, static_cast<uint64_t>(limit_count_));
						out.push_back(')');
					}
					break;

				case operation_type::insert:
					out.append("db.", 3);
					out += collection_name_;
					if (documents_.empty()) {
						out.append(".insertOne(", 11);
						append_json(out, document_);
						out.push_back(')');
					} else {
						out.append(".insertMany([", 13);
						for (size_t i = 0; i < documents_.size(); ++i) {
							if (i > 0) out.append(", ", 2);
							append_json(out, documents_[i]);
						}
						out.append("])", 2);
					}
					break;

				case operation_type::update:
					out.append("db.", 3);
					out += collection_name_;
					out.append(".updateOne(", 11);
					append_json(out, filter_);
					out.append(", { \"$set\": ", 12);
					append_json(out, update_spec_);
					out.append(" })", 3);
					break;

				case operation_type::delete_op:
					out.append("db.", 3);
					out += collection_name_;
					out.append(limit_count_ == 1 ? ".deleteOne(" : ".deleteMany(",
					           limit_count_ == 1 ? 11 : 12);
					append_json(out, filter_);
					out.push_back(')');
					break;

				case operation_type::aggregate:
					out.append("db.", 3);
					out += collection_name_;
					out.append(".aggregate([", 12);
					for (size_t i = 0; i < pipeline_.size(); ++i) {
						if (i > 0) out.append(", ", 2);
						append_json(out, pipeline_[i]);
					}
					out.append("])", 2);
					break;

				default:
					throw std::runtime_error("Invalid MongoDB operation type");
			}

			return out;
		}

		void mongodb_dialect::reset()
		{
			op_type_ = operation_type::none;
			collection_name_.clear();
			filter_.clear();
			projection_.clear();
			sort_spec_.clear();
			limit_count_ = 0;
			skip_count_ = 0;
			document_.clear();
			documents_.clear();
			update_spec_.clear();
			pipeline_.clear();
		}

		database_types mongodb_dialect::get_database_type() const
		{
			return database_types::mongodb;
		}

		void mongodb_dialect::append_json(std::string& out, const std::map<std::string, core::database_value>& data) const
		{
			if (data.empty()) {
				out.append("{}", 2);
				return;
			}

			out.append("{ ", 2);
			bool first = true;
			for (const auto& pair : data) {
				if (!first) out.append(", ", 2);
				out.push_back('"');
				out += pair.first;
				out.append("\": ", 3);
				append_value_json(out, pair.second);
				first = false;
			}
			out.append(" }", 2);
		}

		std::string mongodb_dialect::to_json(const std::map<std::string, core::database_value>& data) const
		{
			std::string out;
			append_json(out, data);
			return out;
		}

		void mongodb_dialect::append_value_json(std::string& out, const core::database_value& value) const
		{
			std::visit([&out](const auto& val) {
				using T = std::decay_t<decltype(val)>;
				if constexpr (std::is_same_v<T, std::string>) {
					out.push_back('"');
					out += val;
					out.push_back('"');
				} else if constexpr (std::is_same_v<T, int64_t>) {
					append_int64(out, val);
				} else if constexpr (std::is_same_v<T, double>) {
					append_double(out, val);
				} else if constexpr (std::is_same_v<T, bool>) {
					out += (val ? "true" : "false");
				} else if constexpr (std::is_same_v<T, std::monostate> || std::is_same_v<T, std::nullptr_t>) {
					out.append("null", 4);
				}
			}, value);
		}

		std::string mongodb_dialect::value_to_json(const core::database_value& value) const
		{
			std::string out;
			append_value_json(out, value);
			return out;
		}
#endif // USE_MONGODB

#ifdef USE_REDIS
		// redis_dialect implementation
		redis_dialect::redis_dialect()
		{
		}

		void redis_dialect::set_query_type(query_type /*type*/)
		{
			// Redis commands don't map directly to query types
		}

		query_dialect::query_type redis_dialect::get_query_type() const
		{
			return query_type::none;
		}

		void redis_dialect::set_select_columns(const std::vector<std::string>& /*columns*/)
		{
			// No-op for Redis
		}

		void redis_dialect::set_from_table(const std::string& /*table*/)
		{
			// No-op for Redis
		}

		void redis_dialect::add_where_condition(const query_condition& /*condition*/)
		{
			// No-op for Redis
		}

		void redis_dialect::add_where_condition(const std::string& /*field*/, const std::string& /*op*/, const core::database_value& /*value*/)
		{
			// No-op for Redis
		}

		void redis_dialect::add_join(const std::string& /*table*/, const std::string& /*condition*/, join_type /*type*/)
		{
			// No-op for Redis
		}

		void redis_dialect::set_group_by(const std::vector<std::string>& /*columns*/)
		{
			// No-op for Redis
		}

		void redis_dialect::set_having(const std::string& /*condition*/)
		{
			// No-op for Redis
		}

		void redis_dialect::add_order_by(const std::string& /*column*/, sort_order /*order*/)
		{
			// No-op for Redis
		}

		void redis_dialect::set_limit(size_t /*count*/)
		{
			// No-op for Redis
		}

		void redis_dialect::set_offset(size_t /*count*/)
		{
			// No-op for Redis
		}

		void redis_dialect::set_insert_table(const std::string& /*table*/)
		{
			// No-op for Redis
		}

		void redis_dialect::set_insert_data(const std::map<std::string, core::database_value>& data)
		{
			// For Redis, we can use HSET to insert hash data
			if (!data.empty()) {
				command_ = "HSET";
				args_.clear();
				args_.push_back(key_);
				for (const auto& pair : data) {
					args_.push_back(pair.first);
					std::visit([this](const auto& val) {
						using T = std::decay_t<decltype(val)>;
						if constexpr (std::is_same_v<T, std::string>) {
							args_.push_back(val);
						} else if constexpr (std::is_same_v<T, int64_t>) {
							args_.push_back(std::to_string(val));
						} else if constexpr (std::is_same_v<T, double>) {
							args_.push_back(std::to_string(val));
						} else if constexpr (std::is_same_v<T, bool>) {
							args_.push_back(val ? "1" : "0");
						} else {
							args_.push_back("");
						}
					}, pair.second);
				}
			}
		}

		void redis_dialect::set_insert_rows(const std::vector<std::map<std::string, core::database_value>>& /*rows*/)
		{
			// Redis doesn't support bulk insert in the same way
		}

		void redis_dialect::set_update_table(const std::string& /*table*/)
		{
			// No-op for Redis
		}

		void redis_dialect::set_update_data(const std::map<std::string, core::database_value>& data)
		{
			if (data.empty()) {
				return;
			}
			for (const auto& pair : data) {
				set_update_value(pair.first, pair.second);
			}
		}

		void redis_dialect::set_update_value(const std::string& field, const core::database_value& value)
		{
			if (command_ != "HSET" || args_.empty()) {
				command_ = "HSET";
				args_.clear();
				args_.push_back(key_);
			}
			std::string serialized;
			std::visit([&serialized](const auto& val) {
				using T = std::decay_t<decltype(val)>;
				if constexpr (std::is_same_v<T, std::string>) {
					serialized = val;
				} else if constexpr (std::is_same_v<T, int64_t>) {
					append_int64(serialized, val);
				} else if constexpr (std::is_same_v<T, double>) {
					append_double(serialized, val);
				} else if constexpr (std::is_same_v<T, bool>) {
					serialized = val ? "1" : "0";
				}
			}, value);

			for (size_t i = 1; i + 1 < args_.size(); i += 2) {
				if (args_[i] == field) {
					args_[i + 1] = std::move(serialized);
					return;
				}
			}
			args_.push_back(field);
			args_.push_back(std::move(serialized));
		}

		void redis_dialect::set_delete_table(const std::string& /*table*/)
		{
			command_ = "DEL";
			args_.clear();
			args_.push_back(key_);
		}

		void redis_dialect::set_collection(const std::string& /*name*/)
		{
			// No-op for Redis
		}

		void redis_dialect::set_key(const std::string& key)
		{
			key_ = key;
			command_ = "GET";
			args_.clear();
			args_.push_back(key);
		}

		std::string redis_dialect::build() const
		{
			std::string out;
			out.reserve(64);
			out += command_;
			for (const auto& arg : args_) {
				out.push_back(' ');
				out += arg;
			}
			return out;
		}

		void redis_dialect::reset()
		{
			command_.clear();
			args_.clear();
			key_.clear();
			value_.clear();
		}

		database_types redis_dialect::get_database_type() const
		{
			return database_types::redis;
		}

		std::vector<std::string> redis_dialect::build_args() const
		{
			std::vector<std::string> result;
			result.push_back(command_);
			result.insert(result.end(), args_.begin(), args_.end());
			return result;
		}
#endif // USE_REDIS

	} // namespace detail

} // namespace kcenon::database
