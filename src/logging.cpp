#include "recorder.hpp"

#include <bloomtest/logging.hpp>

#include <utility>

namespace bloom::test::detail {

namespace {

std::vector<ScopedMessage*>* message_stack() {
    static thread_local std::vector<ScopedMessage*> stack;
    return &stack;
}

}

ScopedMessage::ScopedMessage(std::string text) : text_(std::move(text)) {
    message_stack()->push_back(this);
}

ScopedMessage::~ScopedMessage() {
    auto* stack = message_stack();
    if (!stack->empty() && stack->back() == this) {
        stack->pop_back();
    }
}

std::string scoped_text() {
    std::string text;
    for (const ScopedMessage* message : *message_stack()) {
        if (!text.empty()) {
            text.push_back('\n');
        }
        text += message->text();
    }
    return text;
}

PendingMessage::PendingMessage(Severity severity, SourceLocation where)
    : severity_(severity), where_(where) {}

PendingMessage::PendingMessage(PendingMessage&& other) noexcept
    : MessageStream(std::move(other)), severity_(other.severity_), where_(other.where_) {
    other.armed_ = false;
}

PendingMessage::~PendingMessage() {
    if (armed_) {
        Message message;
        message.severity = severity_;
        message.text = take();
        message.where = where_;
        message.test = recorder().test();
        recorder().message(std::move(message));
    }
}

PendingMessage emit(Severity severity, SourceLocation where) { return PendingMessage(severity, where); }

void fail(std::string message, SourceLocation where) {
    Assertion record;
    record.outcome = Outcome::Failed;
    record.macro_name = "BLOOMTEST_FAIL";
    record.where = where;
    record.message = std::move(message);
    recorder().record(std::move(record), Fatality::Abort);
    throw TestAborted{};
}

void succeed(std::string message, SourceLocation where) {
    Assertion record;
    record.outcome = Outcome::Passed;
    record.macro_name = "BLOOMTEST_SUCCEED";
    record.where = where;
    record.message = std::move(message);
    recorder().record(std::move(record), Fatality::Abort);
    throw TestAborted{};
}

}
