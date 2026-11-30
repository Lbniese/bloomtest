#include "recorder.hpp"
#include "temp.hpp"

#include <bloomtest/assertions.hpp>
#include <bloomtest/logging.hpp>
#include <bloomtest/support/text.hpp>

#include <cstdio>
#include <cmath>
#include <regex>
#include <utility>

namespace bloom::test {

void skip(std::string reason, SourceLocation where) {
    Assertion record;
    record.outcome = Outcome::Skipped;
    record.macro_name = "BLOOMTEST_SKIP";
    record.where = where;
    record.message = reason;
    detail::recorder().record(std::move(record), detail::Fatality::Continue);
    throw TestSkipped{std::move(reason)};
}

void unmet(std::string reason, SourceLocation where) {
    Assertion record;
    record.outcome = Outcome::Unmet;
    record.macro_name = "BLOOMTEST_UNMET";
    record.where = where;
    record.message = reason;
    detail::recorder().record(std::move(record), detail::Fatality::Continue);
    throw TestUnmet{std::move(reason)};
}

std::uint64_t TestResult::count(Outcome outcome) const noexcept {
    std::uint64_t total = 0;
    for (const Assertion& record : records) {
        if (record.outcome == outcome) {
            ++total;
        }
    }
    return total;
}

}

namespace bloom::test::detail {

namespace {

constexpr std::size_t kOperandLimit = 240;
constexpr std::size_t kExcerptLimit = 400;

std::string describe_thrown(const Thrown& thrown) {
    if (!thrown.threw) {
        return "nothing was thrown";
    }
    std::string text = "threw ";
    text += thrown.type != nullptr ? type_name(*thrown.type) : "an object that is not a std::exception";
    if (!thrown.what.empty()) {
        text += ": ";
        text += thrown.what;
    }
    return text;
}

void append_operand(std::string& out, const void* value, Captured::Render render) {
    if (value == nullptr || render == nullptr) {
        return;
    }
    const std::size_t start = out.size();
    render(out, value);
    if (out.size() - start > kOperandLimit) {
        const std::size_t total = out.size() - start;
        out.resize(start + kOperandLimit);
        out += "... (" + std::to_string(total - kOperandLimit) + " more bytes)";
    }
}

std::string describe_byte(std::string_view text, std::size_t index) {
    if (index >= text.size()) {
        return "its end";
    }
    std::string out = "'";
    escape_into(out, text.substr(index, 1));
    out += "'";
    return out;
}

std::string divergence(const Captured& captured) {
    if (!captured.text) {
        return {};
    }
    const std::string_view left = captured.left_text;
    const std::string_view right = captured.right_text;
    std::size_t index = 0;
    while (index < left.size() && index < right.size() && left[index] == right[index]) {
        ++index;
    }
    const bool equal = index == left.size() && index == right.size();
    const std::string_view op = captured.op;
    if (op == "==") {
        if (equal) {
            return {};
        }
        return "strings differ at index " + std::to_string(index) + ": left has " +
               describe_byte(left, index) + ", right has " + describe_byte(right, index);
    }
    if (op == "!=") {
        return equal ? "the strings are equal" : "";
    }
    return {};
}

std::string describe(const Captured& captured, bool partial) {
    std::string out;
    append_operand(out, captured.left, captured.render_left);
    if (captured.op[0] == '\0') {
        if (partial) {
            out += "  (part of the expression)";
        }
        return out;
    }
    out += ' ';
    out += captured.op;
    out += ' ';
    append_operand(out, captured.right, captured.render_right);
    if (captured.render_result != nullptr) {
        out += "  ->  ";
        append_operand(out, captured.result, captured.render_result);
    }
    const std::string hint = divergence(captured);
    if (!hint.empty()) {
        out += '\n';
        out += hint;
    }
    if (partial) {
        out += "  (part of the expression)";
    }
    return out;
}

std::string excerpt(std::string_view text) {
    std::string out = "\"";
    escape_into(out, text.substr(0, kExcerptLimit));
    out += '"';
    if (text.size() > kExcerptLimit) {
        out += " ... (" + std::to_string(text.size() - kExcerptLimit) + " more bytes)";
    }
    return out;
}

std::string quoted(std::string_view text) {
    std::string out;
    append_quoted(out, text);
    return out;
}

}

Recorder& recorder() {
    static Recorder instance;
    return instance;
}

void Recorder::begin(TestResult& result, Hub& hub, bool keep_temp) {
    begin_tmp_scope(keep_temp);
    const std::scoped_lock lock(mutex_);
    if (result_ != nullptr) {
        outer_.push_back(Session{result_, hub_});
    }
    result_ = &result;
    hub_ = &hub;
}

void Recorder::end() {
    {
        const std::scoped_lock lock(mutex_);
        if (outer_.empty()) {
            result_ = nullptr;
            hub_ = nullptr;
        } else {
            result_ = outer_.back().result;
            hub_ = outer_.back().hub;
            outer_.pop_back();
        }
    }

    end_tmp_scope();
}

const TestInfo* Recorder::test() const noexcept {
    const std::scoped_lock lock(mutex_);
    return result_ != nullptr ? result_->info : nullptr;
}

void Recorder::record(Assertion record, Fatality fatality) {
    const std::scoped_lock lock(mutex_);
    if (result_ == nullptr) {

        std::fprintf(stderr, "bloomtest: assertion outside any test ignored at %.*s:%u: %s(%s)\n",
                     static_cast<int>(record.where.file.size()), record.where.file.data(),
                     record.where.line, record.macro_name, record.expression);
        return;
    }
    record.context = scoped_text();
    ++result_->assertions;
    const bool failed = record.outcome == Outcome::Failed;

    if (record.outcome != Outcome::Passed) {
        result_->records.push_back(std::move(record));
    }
    if (failed && fatality == Fatality::Abort) {
        throw TestAborted{};
    }
}

void Recorder::message(Message message) {
    Hub* hub = nullptr;
    {
        const std::scoped_lock lock(mutex_);
        hub = hub_;
    }
    if (hub != nullptr) {
        hub->message(message);
    }
}

void assert_verdict(bool passed, const Decomposer& staged, const char* expression, const char* macro_name,
                    const SourceLocation& where, Fatality fatality) {
    Assertion record;
    record.outcome = passed ? Outcome::Passed : Outcome::Failed;
    record.macro_name = macro_name;
    record.expression = expression;
    record.where = where;

    const Captured& captured = staged.captured;
    if (!passed) {
        record.expansion = describe(captured, captured.left != nullptr && captured.staged_passed != passed);
    }
    recorder().record(std::move(record), fatality);
}

void assert_contains(std::string_view text, std::string_view part, bool expected_present,
                     const char* expression, const char* macro_name, const SourceLocation& where,
                     Fatality fatality) {
    const bool present = text.find(part) != std::string_view::npos;
    Assertion record;
    record.outcome = present == expected_present ? Outcome::Passed : Outcome::Failed;
    record.macro_name = macro_name;
    record.expression = expression;
    record.where = where;
    if (present != expected_present) {
        record.expansion = expected_present ? "not found in" : "present in";
        record.message = "the text (" + std::to_string(text.size()) + " bytes): " + excerpt(text);
    }
    recorder().record(std::move(record), fatality);
}

void assert_matches(std::string_view text, std::string_view pattern, bool expected_match,
                    const char* expression, const char* macro_name, const SourceLocation& where,
                    Fatality fatality) {
    Assertion record;
    record.macro_name = macro_name;
    record.expression = expression;
    record.where = where;
    bool found = false;
    std::string problem;
    try {
        found = text::Regex(pattern).search(text);
    } catch (const std::regex_error& error) {
        problem = std::string("invalid regular expression ") + quoted(pattern) + ": " + error.what();
    }
    if (!problem.empty()) {
        record.outcome = Outcome::Failed;
        record.expansion = "invalid pattern";
        record.message = problem;
    } else {
        record.outcome = found == expected_match ? Outcome::Passed : Outcome::Failed;
        if (found != expected_match) {
            record.expansion = expected_match ? "no match in" : "matched";
            record.message = "the text (" + std::to_string(text.size()) + " bytes): " + excerpt(text);
        }
    }
    recorder().record(std::move(record), fatality);
}

void record_near(double left, double right, double tolerance, const char* left_text,
                 const char* right_text, const char* tolerance_text, const char* macro_name,
                 const SourceLocation& where, Fatality fatality) {
    const double distance = std::fabs(left - right);
    const bool passed = distance <= tolerance;
    Assertion record;
    record.outcome = passed ? Outcome::Passed : Outcome::Failed;
    record.macro_name = macro_name;
    record.expression = left_text;
    record.where = where;
    if (!passed) {
        record.expansion = "|" + std::string(left_text) + " - " + right_text + "| = " + std::to_string(distance) +
                           " exceeds " + tolerance_text + " (" + std::to_string(left) + " vs " +
                           std::to_string(right) + ")";
        record.message = "expected " + std::string(left_text) + " to be within " + tolerance_text + " of " +
                         right_text;
    }
    recorder().record(std::move(record), fatality);
}

void record_throws(const Thrown& thrown, bool passed, std::string_view expectation,
                   const char* expression, const char* macro_name, const SourceLocation& where,
                   Fatality fatality) {
    Assertion record;
    record.outcome = passed ? Outcome::Passed : Outcome::Failed;
    record.macro_name = macro_name;
    record.expression = expression;
    record.where = where;
    if (!passed) {
        record.expansion = describe_thrown(thrown);
        record.message = "expected " + std::string(expectation);
    }
    recorder().record(std::move(record), fatality);
}

void assert_throws_matches(const Thrown& thrown, bool of_type, std::string expected_type,
                           std::string_view pattern, const char* expression, const char* macro_name,
                           const SourceLocation& where, Fatality fatality) {
    Assertion record;
    record.macro_name = macro_name;
    record.expression = expression;
    record.where = where;
    bool found = false;
    std::string problem;
    try {
        found = text::Regex(pattern).search(thrown.what);
    } catch (const std::regex_error& error) {
        problem = std::string("invalid regular expression ") + quoted(pattern) + ": " + error.what();
    }
    if (!problem.empty()) {
        record.outcome = Outcome::Failed;
        record.expansion = "invalid pattern";
        record.message = problem;
    } else {
        record.outcome = of_type && found ? Outcome::Passed : Outcome::Failed;
        if (record.outcome == Outcome::Failed) {
            record.expansion = describe_thrown(thrown);
            record.message = "expected an exception of type " + expected_type + " whose what() matches " +
                             quoted(pattern);
        }
    }
    recorder().record(std::move(record), fatality);
}

}
