// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

#include <kcenon/database/query_builder.h>
#include "core/numeric_utils.h"
#include <algorithm>
#include <stdexcept>

namespace kcenon::database
{
	// query_condition implementation
	query_condition::query_condition(const std::string& field, const std::string& op, const core::database_value& value)
		: field_(field), operator_(op), value_(value)
	{
	}

	query_condition::query_condition()
	{
	}

	void query_condition::append_sql(std::string& out) const
	{
		if (!raw_condition_.empty()) {
			out += raw_condition_;
			return;
		}

		if (!sub_conditions_.empty()) {
			out.push_back('(');
			for (size_t i = 0; i < sub_conditions_.size(); ++i) {
				if (i > 0) {
					out.push_back(' ');
					out += logical_operator_;
					out.push_back(' ');
				}
				sub_conditions_[i].append_sql(out);
			}
			out.push_back(')');
			return;
		}

		out.reserve(out.size() + field_.size() + operator_.size() + 16);
		out += field_;
		out.push_back(' ');
		out += operator_;
		out.push_back(' ');

		std::visit([&out](const auto& val) {
			using T = std::decay_t<decltype(val)>;
			if constexpr (std::is_same_v<T, std::string>) {
				detail::append_quoted_sql_string(out, val);
			} else if constexpr (std::is_same_v<T, int64_t>) {
				detail::append_int64(out, val);
			} else if constexpr (std::is_same_v<T, double>) {
				detail::append_double(out, val);
			} else if constexpr (std::is_same_v<T, bool>) {
				out += (val ? "TRUE" : "FALSE");
			} else if constexpr (std::is_same_v<T, std::nullptr_t> || std::is_same_v<T, std::monostate>) {
				out.append("NULL", 4);
			}
		}, value_);
	}

	std::string query_condition::to_sql() const
	{
		std::string out;
		out.reserve(64);
		append_sql(out);
		return out;
	}

	void query_condition::append_mongodb(std::string& out) const
	{
		if (!raw_condition_.empty()) {
			out += raw_condition_;
			return;
		}

		if (!sub_conditions_.empty()) {
			const char* mongo_op = (logical_operator_ == "AND") ? "$and" : "$or";
			out.append("{ \"", 3);
			out += mongo_op;
			out.append("\": [", 4);
			for (size_t i = 0; i < sub_conditions_.size(); ++i) {
				if (i > 0) out.append(", ", 2);
				sub_conditions_[i].append_mongodb(out);
			}
			out.append("] }", 3);
			return;
		}

		auto append_mongo_val = [&out](const core::database_value& v) {
			std::visit([&out](const auto& val) {
				using T = std::decay_t<decltype(val)>;
				if constexpr (std::is_same_v<T, std::string>) {
					out.push_back('"');
					out += val;
					out.push_back('"');
				} else if constexpr (std::is_same_v<T, int64_t>) {
					detail::append_int64(out, val);
				} else if constexpr (std::is_same_v<T, double>) {
					detail::append_double(out, val);
				} else if constexpr (std::is_same_v<T, bool>) {
					out += (val ? "true" : "false");
				} else if constexpr (std::is_same_v<T, std::nullptr_t> || std::is_same_v<T, std::monostate>) {
					out.append("null", 4);
				}
			}, v);
		};

		out.append("{ \"", 3);
		out += field_;
		out.append("\": ", 3);

		if (operator_ == "=") {
			append_mongo_val(value_);
		} else {
			const char* mongo_op = "$eq";
			if (operator_ == ">") mongo_op = "$gt";
			else if (operator_ == ">=") mongo_op = "$gte";
			else if (operator_ == "<") mongo_op = "$lt";
			else if (operator_ == "<=") mongo_op = "$lte";
			else if (operator_ == "!=") mongo_op = "$ne";

			out.append("{ \"", 3);
			out += mongo_op;
			out.append("\": ", 3);
			append_mongo_val(value_);
			out.append(" }", 2);
		}

		out.append(" }", 2);
	}

	std::string query_condition::to_mongodb() const
	{
		std::string out;
		out.reserve(64);
		append_mongodb(out);
		return out;
	}

	std::string query_condition::to_redis() const
	{
		return raw_condition_;
	}

	query_condition query_condition::operator&&(const query_condition& other) const
	{
		query_condition result;
		result.sub_conditions_.push_back(*this);
		result.sub_conditions_.push_back(other);
		result.logical_operator_ = "AND";
		return result;
	}

	query_condition query_condition::operator||(const query_condition& other) const
	{
		query_condition result;
		result.sub_conditions_.push_back(*this);
		result.sub_conditions_.push_back(other);
		result.logical_operator_ = "OR";
		return result;
	}

	// query_builder implementation using Strategy pattern
	query_builder::query_builder(database_types db_type)
		: db_type_(db_type)
	{
		ensure_dialect();
	}

	query_builder& query_builder::for_database(database_types db_type)
	{
		if (db_type_ != db_type) {
			db_type_ = db_type;
			dialect_.reset();
			ensure_dialect();
		}
		return *this;
	}

	query_builder& query_builder::select(const std::vector<std::string>& columns)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_select_columns(columns);
		}
		return *this;
	}

	query_builder& query_builder::from(const std::string& table)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_from_table(table);
		}
		return *this;
	}

	query_builder& query_builder::where(const std::string& field, const std::string& op, const core::database_value& value)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->add_where_condition(field, op, value);
		}
		return *this;
	}

	query_builder& query_builder::where(const query_condition& condition)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->add_where_condition(condition);
		}
		return *this;
	}

	query_builder& query_builder::join(const std::string& table, const std::string& condition, join_type type)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->add_join(table, condition, type);
		}
		return *this;
	}

	query_builder& query_builder::order_by(const std::string& column, sort_order order)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->add_order_by(column, order);
		}
		return *this;
	}

	query_builder& query_builder::group_by(const std::vector<std::string>& columns)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_group_by(columns);
		}
		return *this;
	}

	query_builder& query_builder::group_by(const std::string& column)
	{
		return group_by(std::vector<std::string>{column});
	}

	query_builder& query_builder::having(const std::string& condition)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_having(condition);
		}
		return *this;
	}

	query_builder& query_builder::limit(size_t count)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_limit(count);
		}
		return *this;
	}

	query_builder& query_builder::offset(size_t count)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_offset(count);
		}
		return *this;
	}

	query_builder& query_builder::insert_into(const std::string& table)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_insert_table(table);
		}
		return *this;
	}

	query_builder& query_builder::values(const std::map<std::string, core::database_value>& data)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_insert_data(data);
		}
		return *this;
	}

	query_builder& query_builder::values(const std::vector<std::map<std::string, core::database_value>>& rows)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_insert_rows(rows);
		}
		return *this;
	}

	query_builder& query_builder::update(const std::string& table)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_update_table(table);
		}
		return *this;
	}

	query_builder& query_builder::set(const std::string& field, const core::database_value& value)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_update_value(field, value);
		}
		return *this;
	}

	query_builder& query_builder::set(const std::map<std::string, core::database_value>& data)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_update_data(data);
		}
		return *this;
	}

	query_builder& query_builder::delete_from(const std::string& table)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_delete_table(table);
		}
		return *this;
	}

	query_builder& query_builder::collection(const std::string& name)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_collection(name);
		}
		return *this;
	}

	query_builder& query_builder::key(const std::string& key)
	{
		ensure_dialect();
		if (dialect_) {
			dialect_->set_key(key);
		}
		return *this;
	}

	std::string query_builder::build() const
	{
		if (dialect_) {
			return dialect_->build();
		}
		return "";
	}

	core::database_result query_builder::execute(core::database_backend* db) const
	{
		if (!db) {
			return {};
		}

		std::string query = build();
		if (query.empty()) {
			return {};
		}

		auto result = db->select_query(query);
		if (result.is_err()) {
			return {};
		}
		return result.value();
	}

	void query_builder::reset()
	{
		if (dialect_) {
			dialect_->reset();
		}
	}

	database_types query_builder::get_database_type() const
	{
		return db_type_;
	}

	void query_builder::ensure_dialect()
	{
		if (!dialect_ && db_type_ != database_types::none) {
			dialect_ = create_dialect(db_type_);
		}
	}

} // namespace kcenon::database
