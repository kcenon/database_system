// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

#include <kcenon/database/query/immutable_query_builder.h>
#include "core/numeric_utils.h"
#include <algorithm>

namespace kcenon::database
{
	// Public constructor
	immutable_query_builder::immutable_query_builder(const std::string& table)
		: table_(table)
		, select_fields_()
		, conditions_()
		, order_by_()
		, limit_(std::nullopt)
		, offset_(std::nullopt)
		, joins_()
		, group_by_fields_()
		, having_clause_()
	{
	}

	// Private constructor for copy-with-modification
	immutable_query_builder::immutable_query_builder(
		std::string table,
		std::vector<std::string> select_fields,
		std::vector<query_condition> conditions,
		std::vector<std::pair<std::string, sort_order>> order_by,
		std::optional<uint32_t> limit,
		std::optional<uint32_t> offset,
		std::vector<std::tuple<std::string, std::string, join_type>> joins,
		std::vector<std::string> group_by_fields,
		std::string having_clause
	)
		: table_(std::move(table))
		, select_fields_(std::move(select_fields))
		, conditions_(std::move(conditions))
		, order_by_(std::move(order_by))
		, limit_(limit)
		, offset_(offset)
		, joins_(std::move(joins))
		, group_by_fields_(std::move(group_by_fields))
		, having_clause_(std::move(having_clause))
	{
	}

	immutable_query_builder immutable_query_builder::select(std::vector<std::string> fields) const &
	{
		return immutable_query_builder(
			table_,
			std::move(fields),
			conditions_,
			order_by_,
			limit_,
			offset_,
			joins_,
			group_by_fields_,
			having_clause_
		);
	}

	immutable_query_builder immutable_query_builder::select(std::vector<std::string> fields) &&
	{
		select_fields_ = std::move(fields);
		return std::move(*this);
	}

	immutable_query_builder immutable_query_builder::where(const std::string& field, const std::string& op, const core::database_value& value) const &
	{
		auto new_conditions = conditions_;
		new_conditions.emplace_back(field, op, value);

		return immutable_query_builder(
			table_,
			select_fields_,
			std::move(new_conditions),
			order_by_,
			limit_,
			offset_,
			joins_,
			group_by_fields_,
			having_clause_
		);
	}

	immutable_query_builder immutable_query_builder::where(const std::string& field, const std::string& op, const core::database_value& value) &&
	{
		conditions_.emplace_back(field, op, value);
		return std::move(*this);
	}

	immutable_query_builder immutable_query_builder::where(const query_condition& condition) const &
	{
		auto new_conditions = conditions_;
		new_conditions.push_back(condition);

		return immutable_query_builder(
			table_,
			select_fields_,
			std::move(new_conditions),
			order_by_,
			limit_,
			offset_,
			joins_,
			group_by_fields_,
			having_clause_
		);
	}

	immutable_query_builder immutable_query_builder::where(const query_condition& condition) &&
	{
		conditions_.push_back(condition);
		return std::move(*this);
	}

	immutable_query_builder immutable_query_builder::order_by(const std::string& field, sort_order order) const &
	{
		auto new_order_by = order_by_;
		new_order_by.emplace_back(field, order);

		return immutable_query_builder(
			table_,
			select_fields_,
			conditions_,
			std::move(new_order_by),
			limit_,
			offset_,
			joins_,
			group_by_fields_,
			having_clause_
		);
	}

	immutable_query_builder immutable_query_builder::order_by(const std::string& field, sort_order order) &&
	{
		order_by_.emplace_back(field, order);
		return std::move(*this);
	}

	immutable_query_builder immutable_query_builder::limit(uint32_t count) const &
	{
		return immutable_query_builder(
			table_,
			select_fields_,
			conditions_,
			order_by_,
			count,
			offset_,
			joins_,
			group_by_fields_,
			having_clause_
		);
	}

	immutable_query_builder immutable_query_builder::limit(uint32_t count) &&
	{
		limit_ = count;
		return std::move(*this);
	}

	immutable_query_builder immutable_query_builder::offset(uint32_t count) const &
	{
		return immutable_query_builder(
			table_,
			select_fields_,
			conditions_,
			order_by_,
			limit_,
			count,
			joins_,
			group_by_fields_,
			having_clause_
		);
	}

	immutable_query_builder immutable_query_builder::offset(uint32_t count) &&
	{
		offset_ = count;
		return std::move(*this);
	}

	immutable_query_builder immutable_query_builder::join(const std::string& table, const std::string& condition, join_type type) const &
	{
		auto new_joins = joins_;
		new_joins.emplace_back(table, condition, type);

		return immutable_query_builder(
			table_,
			select_fields_,
			conditions_,
			order_by_,
			limit_,
			offset_,
			std::move(new_joins),
			group_by_fields_,
			having_clause_
		);
	}

	immutable_query_builder immutable_query_builder::join(const std::string& table, const std::string& condition, join_type type) &&
	{
		joins_.emplace_back(table, condition, type);
		return std::move(*this);
	}

	immutable_query_builder immutable_query_builder::group_by(std::vector<std::string> fields) const &
	{
		return immutable_query_builder(
			table_,
			select_fields_,
			conditions_,
			order_by_,
			limit_,
			offset_,
			joins_,
			std::move(fields),
			having_clause_
		);
	}

	immutable_query_builder immutable_query_builder::group_by(std::vector<std::string> fields) &&
	{
		group_by_fields_ = std::move(fields);
		return std::move(*this);
	}

	immutable_query_builder immutable_query_builder::having(const std::string& condition) const &
	{
		return immutable_query_builder(
			table_,
			select_fields_,
			conditions_,
			order_by_,
			limit_,
			offset_,
			joins_,
			group_by_fields_,
			condition
		);
	}

	immutable_query_builder immutable_query_builder::having(const std::string& condition) &&
	{
		having_clause_ = condition;
		return std::move(*this);
	}

	std::string immutable_query_builder::build() const
	{
		return build_for_database(database_types::postgres);
	}

	std::string immutable_query_builder::build_for_database(database_types db_type) const
	{
		std::string query;
		const std::size_t estimated_size =
			64 + table_.size() + select_fields_.size() * 16 +
			joins_.size() * 48 + conditions_.size() * 32 +
			group_by_fields_.size() * 16 + order_by_.size() * 24 +
			having_clause_.size();
		query.reserve(estimated_size);

		// SELECT clause
		query.append("SELECT ", 7);
		if (select_fields_.empty())
		{
			query.push_back('*');
		}
		else
		{
			for (size_t i = 0; i < select_fields_.size(); ++i)
			{
				if (i > 0)
					query.append(", ", 2);
				append_escaped_identifier(query, select_fields_[i], db_type);
			}
		}

		// FROM clause
		query.append(" FROM ", 6);
		append_escaped_identifier(query, table_, db_type);

		// JOIN clauses
		for (const auto& [join_table, join_condition, join_type_val] : joins_)
		{
			query.push_back(' ');
			query += join_type_to_string(join_type_val);
			query.append(" JOIN ", 6);
			append_escaped_identifier(query, join_table, db_type);
			query.append(" ON ", 4);
			query += join_condition;
		}

		// WHERE clause
		if (!conditions_.empty())
		{
			query.append(" WHERE ", 7);
			for (size_t i = 0; i < conditions_.size(); ++i)
			{
				if (i > 0)
					query.append(" AND ", 5);
				conditions_[i].append_sql(query);
			}
		}

		// GROUP BY clause
		if (!group_by_fields_.empty())
		{
			query.append(" GROUP BY ", 10);
			for (size_t i = 0; i < group_by_fields_.size(); ++i)
			{
				if (i > 0)
					query.append(", ", 2);
				append_escaped_identifier(query, group_by_fields_[i], db_type);
			}
		}

		// HAVING clause
		if (!having_clause_.empty())
		{
			query.append(" HAVING ", 8);
			query += having_clause_;
		}

		// ORDER BY clause
		if (!order_by_.empty())
		{
			query.append(" ORDER BY ", 10);
			for (size_t i = 0; i < order_by_.size(); ++i)
			{
				if (i > 0)
					query.append(", ", 2);
				append_escaped_identifier(query, order_by_[i].first, db_type);
				query += (order_by_[i].second == sort_order::asc ? " ASC" : " DESC");
			}
		}

		// LIMIT clause
		if (limit_.has_value())
		{
			query.append(" LIMIT ", 7);
			detail::append_uint64(query, static_cast<uint64_t>(limit_.value()));
		}

		// OFFSET clause
		if (offset_.has_value())
		{
			query.append(" OFFSET ", 8);
			detail::append_uint64(query, static_cast<uint64_t>(offset_.value()));
		}

		return query;
	}

	void immutable_query_builder::append_escaped_identifier(std::string& out, const std::string& identifier, database_types db_type) const
	{
		switch (db_type)
		{
		case database_types::postgres:
		case database_types::sqlite:
			out.reserve(out.size() + identifier.size() + 2);
			out.push_back('"');
			out += identifier;
			out.push_back('"');
			break;
		default:
			out += identifier;
			break;
		}
	}

	std::string immutable_query_builder::escape_identifier(const std::string& identifier, database_types db_type) const
	{
		std::string out;
		append_escaped_identifier(out, identifier, db_type);
		return out;
	}

	std::string immutable_query_builder::format_value(const core::database_value& value, database_types /*db_type*/) const
	{
		std::string out;
		if (std::holds_alternative<std::string>(value))
		{
			detail::append_quoted_sql_string(out, std::get<std::string>(value));
		}
		else if (std::holds_alternative<int64_t>(value))
		{
			detail::append_int64(out, std::get<int64_t>(value));
		}
		else if (std::holds_alternative<double>(value))
		{
			detail::append_double(out, std::get<double>(value));
		}
		else if (std::holds_alternative<bool>(value))
		{
			out = std::get<bool>(value) ? "TRUE" : "FALSE";
		}
		else if (std::holds_alternative<std::nullptr_t>(value))
		{
			out = "NULL";
		}
		else
		{
			out = "NULL";
		}
		return out;
	}

	std::string immutable_query_builder::join_type_to_string(join_type type) const
	{
		switch (type)
		{
		case join_type::inner:
			return "INNER";
		case join_type::left:
			return "LEFT";
		case join_type::right:
			return "RIGHT";
		case join_type::full_outer:
			return "FULL OUTER";
		case join_type::cross:
			return "CROSS";
		default:
			return "INNER";
		}
	}

} // namespace kcenon::database
