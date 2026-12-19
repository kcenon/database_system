// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, kcenon
// See the LICENSE file in the project root for full license information.

#pragma once

#include <kcenon/database/core/database_backend.h>
#include "core/numeric_utils.h"

#ifdef USE_POSTGRESQL
#include <pqxx/pqxx>
#elif defined(HAVE_LIBPQ)
#include "libpq-fe.h"
#endif

#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace kcenon::database::detail
{

inline constexpr unsigned int kPgBoolOid = 16;
inline constexpr unsigned int kPgInt8Oid = 20;
inline constexpr unsigned int kPgInt2Oid = 21;
inline constexpr unsigned int kPgInt4Oid = 23;
inline constexpr unsigned int kPgFloat4Oid = 700;
inline constexpr unsigned int kPgFloat8Oid = 701;

inline bool is_pg_integer_oid(unsigned int oid) noexcept
{
	return oid == kPgInt8Oid || oid == kPgInt4Oid || oid == kPgInt2Oid;
}

inline bool is_pg_float_oid(unsigned int oid) noexcept
{
	return oid == kPgFloat8Oid || oid == kPgFloat4Oid;
}

#ifdef USE_POSTGRESQL
inline void materialize_pqxx_result(
	const pqxx::result& pqxx_result,
	core::database_result& out_result)
{
	const auto num_rows = static_cast<std::size_t>(pqxx_result.size());
	out_result.reserve(out_result.size() + num_rows);
	if (num_rows == 0) {
		return;
	}

	const pqxx::row_size_type num_cols = pqxx_result.columns();
	std::vector<std::string> col_names;
	std::vector<pqxx::oid> col_types;
	col_names.reserve(static_cast<std::size_t>(num_cols));
	col_types.reserve(static_cast<std::size_t>(num_cols));

	for (pqxx::row_size_type c = 0; c < num_cols; ++c) {
		const char* name = pqxx_result.column_name(c);
		col_names.emplace_back(name ? name : "");
		col_types.push_back(pqxx_result.column_type(c));
	}

	for (const auto& row : pqxx_result) {
		core::database_row db_row;
		for (pqxx::row_size_type c = 0; c < num_cols; ++c) {
			const auto idx = static_cast<std::size_t>(c);
			const auto field = row[c];
			if (field.is_null()) {
				db_row.insert_or_assign(col_names[idx], nullptr);
				continue;
			}

			const std::string_view sv = field.view();
			const unsigned int type_oid = col_types[idx];

			if (is_pg_integer_oid(type_oid)) {
				int64_t val = 0;
				if (fast_parse_int64(sv, val)) {
					db_row.insert_or_assign(col_names[idx], val);
				} else {
					db_row.insert_or_assign(col_names[idx], field.as<int64_t>());
				}
			} else if (is_pg_float_oid(type_oid)) {
				double val = 0.0;
				if (fast_parse_double(sv, val)) {
					db_row.insert_or_assign(col_names[idx], val);
				} else {
					db_row.insert_or_assign(col_names[idx], field.as<double>());
				}
			} else if (type_oid == kPgBoolOid) {
				db_row.insert_or_assign(
					col_names[idx],
					!sv.empty() && (sv[0] == 't' || sv[0] == '1'));
			} else {
				db_row.insert_or_assign(col_names[idx], std::string(sv));
			}
		}
		out_result.push_back(std::move(db_row));
	}
}
#elif defined(HAVE_LIBPQ)
inline void materialize_libpq_result(
	PGresult* pg_result,
	core::database_result& out_result)
{
	const int rows = PQntuples(pg_result);
	const int cols = PQnfields(pg_result);
	out_result.reserve(out_result.size() + static_cast<std::size_t>(rows));
	if (rows <= 0 || cols <= 0) {
		return;
	}

	std::vector<std::string> col_names;
	std::vector<Oid> col_types;
	col_names.reserve(static_cast<std::size_t>(cols));
	col_types.reserve(static_cast<std::size_t>(cols));

	for (int col = 0; col < cols; ++col) {
		const char* name = PQfname(pg_result, col);
		col_names.emplace_back(name ? name : "");
		col_types.push_back(PQftype(pg_result, col));
	}

	for (int row = 0; row < rows; ++row) {
		core::database_row db_row;
		for (int col = 0; col < cols; ++col) {
			const auto idx = static_cast<std::size_t>(col);
			if (PQgetisnull(pg_result, row, col)) {
				db_row.insert_or_assign(col_names[idx], nullptr);
				continue;
			}

			const char* value = PQgetvalue(pg_result, row, col);
			const int len = PQgetlength(pg_result, row, col);
			const std::string_view sv(
				value ? value : "",
				len > 0 ? static_cast<std::size_t>(len) : 0);
			const Oid type_oid = col_types[idx];

			if (is_pg_integer_oid(type_oid)) {
				int64_t val = 0;
				if (!fast_parse_int64(sv, val)) {
					val = static_cast<int64_t>(std::stoll(std::string(sv)));
				}
				db_row.insert_or_assign(col_names[idx], val);
			} else if (is_pg_float_oid(type_oid)) {
				double val = 0.0;
				if (!fast_parse_double(sv, val)) {
					val = std::stod(std::string(sv));
				}
				db_row.insert_or_assign(col_names[idx], val);
			} else if (type_oid == kPgBoolOid) {
				db_row.insert_or_assign(
					col_names[idx],
					!sv.empty() && (sv[0] == 't' || sv[0] == '1'));
			} else {
				db_row.insert_or_assign(col_names[idx], std::string(sv));
			}
		}
		out_result.push_back(std::move(db_row));
	}
}
#endif

} // namespace kcenon::database::detail
