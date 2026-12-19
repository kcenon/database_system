// SPDX-License-Identifier: Apache-2.0 WITH LLVM-exception
// Copyright (c) 2025, 🍀☀🌕🌥 🌊
// See the LICENSE file in the project root for full license information.

#include <kcenon/database/query_builder/condition_builder.h>

namespace kcenon::database::query {

condition_builder::condition_builder()
    : current_group_level_(0) {}

condition_builder& condition_builder::add(const condition& cond, logical_op op) {
    condition_node node;
    node.cond = cond;
    node.op = op;
    node.group_level = current_group_level_;
    node.is_group_start = false;
    node.is_group_end = false;
    nodes_.push_back(node);
    return *this;
}

condition_builder& condition_builder::add(const std::string& field, const std::string& operator_,
                                         const core::database_value& value, logical_op op) {
    condition cond;
    cond.field = field;
    cond.op = operator_;
    cond.value = value;
    return add(cond, op);
}

condition_builder& condition_builder::add_raw(const std::string& raw, logical_op op) {
    condition cond;
    cond.raw = raw;
    return add(cond, op);
}

condition_builder& condition_builder::begin_group() {
    condition_node node;
    node.group_level = current_group_level_;
    node.is_group_start = true;
    node.is_group_end = false;
    node.op = logical_op::AND;  // Default, will be overridden
    nodes_.push_back(node);

    current_group_level_++;
    return *this;
}

condition_builder& condition_builder::end_group() {
    if (current_group_level_ > 0) {
        current_group_level_--;

        condition_node node;
        node.group_level = current_group_level_;
        node.is_group_start = false;
        node.is_group_end = true;
        node.op = logical_op::AND;
        nodes_.push_back(node);
    }
    return *this;
}

std::string condition_builder::build(const value_formatter& formatter) const {
    if (nodes_.empty()) {
        return "";
    }

    std::string out;
    out.reserve(nodes_.size() * 32);
    bool first = true;

    for (const auto& node : nodes_) {
        if (node.is_group_start) {
            if (!first) {
                out.push_back(' ');
                out += logical_op_str(node.op);
                out.push_back(' ');
            }
            out.push_back('(');
            first = true;
            continue;
        }

        if (node.is_group_end) {
            out.push_back(')');
            first = false;
            continue;
        }

        if (!first) {
            out.push_back(' ');
            out += logical_op_str(node.op);
            out.push_back(' ');
        }

        append_condition(out, node.cond, formatter);
        first = false;
    }

    return out;
}

bool condition_builder::empty() const {
    return nodes_.empty();
}

void condition_builder::clear() {
    nodes_.clear();
    current_group_level_ = 0;
}

void condition_builder::append_condition(std::string& out,
                                         const condition& cond,
                                         const value_formatter& formatter) const {
    if (cond.is_raw()) {
        out += cond.raw;
        return;
    }

    out += formatter.escape_identifier(cond.field);
    out.push_back(' ');
    out += cond.op;

    if (cond.op == "IS NULL" || cond.op == "IS NOT NULL") {
        return;
    }

    out.push_back(' ');
    out += formatter.format(cond.value);
}

std::string condition_builder::format_condition(const condition& cond,
                                               const value_formatter& formatter) const {
    std::string out;
    append_condition(out, cond, formatter);
    return out;
}

const char* condition_builder::logical_op_str(logical_op op) const noexcept {
    switch (op) {
        case logical_op::AND:
            return "AND";
        case logical_op::OR:
            return "OR";
        default:
            return "AND";
    }
}

std::string condition_builder::logical_op_to_string(logical_op op) const {
    return logical_op_str(op);
}

} // namespace kcenon::database::query
