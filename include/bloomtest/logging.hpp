#pragma once

#include <bloomtest/assertions.hpp>
#include <bloomtest/location.hpp>
#include <bloomtest/print.hpp>
#include <bloomtest/reporter.hpp>

#include <string>
#include <string_view>
#include <utility>

namespace bloom::test::detail {

class MessageStream {
public:
    MessageStream() = default;
    MessageStream(MessageStream&&) noexcept = default;
    MessageStream& operator=(MessageStream&&) noexcept = default;
    MessageStream(const MessageStream&) = delete;
    MessageStream& operator=(const MessageStream&) = delete;

    template <class T>
    MessageStream& operator<<(const T& value) & {
        append(value);
        return *this;
    }

    template <class T>
    MessageStream&& operator<<(const T& value) && {
        append(value);
        return std::move(*this);
    }

    const std::string& text() const noexcept { return buffer_; }
    std::string take() noexcept { return std::move(buffer_); }

protected:
    template <class T>
    void append(const T& value) {
        bloom::test::write(buffer_, value);
    }

private:
    std::string buffer_;
};

class ScopedMessage {
public:
    explicit ScopedMessage(std::string text);
    ScopedMessage(MessageStream&& stream) : ScopedMessage(stream.take()) {}
    ~ScopedMessage();

    const std::string& text() const noexcept { return text_; }

    ScopedMessage(const ScopedMessage&) = delete;
    ScopedMessage& operator=(const ScopedMessage&) = delete;
    ScopedMessage(ScopedMessage&&) = delete;
    ScopedMessage& operator=(ScopedMessage&&) = delete;

private:
    std::string text_;
};

inline MessageStream scoped_info() { return MessageStream(); }

class PendingMessage : public MessageStream {
public:
    PendingMessage(Severity severity, SourceLocation where);
    PendingMessage(PendingMessage&& other) noexcept;
    ~PendingMessage();

    PendingMessage(const PendingMessage&) = delete;
    PendingMessage& operator=(const PendingMessage&) = delete;

    template <class T>
    PendingMessage&& operator<<(const T& value) && {
        append(value);
        return std::move(*this);
    }

private:
    Severity severity_;
    SourceLocation where_;
    bool armed_ = true;
};

PendingMessage emit(Severity severity, SourceLocation where);

[[noreturn]] void fail(std::string message, SourceLocation where);

[[noreturn]] void succeed(std::string message, SourceLocation where);

std::string scoped_text();

}

#define BLOOMTEST_INFO(...)                                                                    \
    ::bloom::test::detail::ScopedMessage BLOOMTEST_UNIQUE(bloomtest_scoped_message_) =          \
        ::bloom::test::detail::scoped_info() << __VA_ARGS__

#define BLOOMTEST_CAPTURE(...) BLOOMTEST_INFO(BLOOMTEST_STRINGIFY(__VA_ARGS__) << " = " << (__VA_ARGS__))

#define BLOOMTEST_MESSAGE(...) ::bloom::test::detail::emit(::bloom::test::Severity::Info, ::bloom::test::SourceLocation::current()) << __VA_ARGS__

#define BLOOMTEST_WARN(...) ::bloom::test::detail::emit(::bloom::test::Severity::Warning, ::bloom::test::SourceLocation::current()) << __VA_ARGS__

#define BLOOMTEST_FAIL(...) \
    ::bloom::test::detail::fail((::bloom::test::detail::MessageStream() << __VA_ARGS__).take(), ::bloom::test::SourceLocation::current())

#define BLOOMTEST_SUCCEED(...) \
    ::bloom::test::detail::succeed((::bloom::test::detail::MessageStream() << __VA_ARGS__).take(), ::bloom::test::SourceLocation::current())

#define BLOOMTEST_SKIP(...) \
    ::bloom::test::skip((::bloom::test::detail::MessageStream() << __VA_ARGS__).take())

#define BLOOMTEST_UNMET(...) \
    ::bloom::test::unmet((::bloom::test::detail::MessageStream() << __VA_ARGS__).take())
