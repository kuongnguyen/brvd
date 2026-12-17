#include "brvd/simulator.hpp"
#include <algorithm>
#include <limits>
namespace brvd {
Status SimulatedObdTransport::connect() noexcept { connected_ = true; return Status::Ok; }
void SimulatedObdTransport::disconnect() noexcept { connected_ = false; cancel(); }
void SimulatedObdTransport::cancel() noexcept { pending_ = false; }
Status SimulatedObdTransport::submit(std::string_view text, std::uint64_t& transaction) noexcept {
    const auto request = parse_request(text);
    if (!request) return Status::InvalidRequest;
    // The simulator answers only the core Mode 01 set; the wider live catalog is not simulated here.
    bool simulated = request->mode == 0x01;
    if (simulated) {
        simulated = false;
        for (auto pid : kAllowedPids) simulated = simulated || pid == request->pid;
    }
    if (!simulated) return Status::InvalidRequest;
    if (!connected_) return Status::Disconnected;
    if (pending_) return Status::Busy;
    if (sequence_ == std::numeric_limits<std::uint64_t>::max()) return Status::Exhausted;
    ++sequence_;
    transaction = sequence_;
    request_ = *request;
    started_ = last_emission_ = clock_.now();
    position_ = 0;
    generate();
    pending_ = true;
    return Status::Ok;
}
Status SimulatedObdTransport::receive(ResponseChunk& chunk) noexcept {
    if (!connected_) return Status::Disconnected;
    if (!pending_ || plan_.drop) return Status::NoResponse;
    const auto now = clock_.now();
    const auto origin = position_ == 0 ? started_ : last_emission_;
    const auto wait = position_ == 0 ? plan_.delay : plan_.fragment_gap;
    if (now < origin || now - origin < wait) return Status::NoResponse;
    chunk = {};
    chunk.transaction = sequence_;
    chunk.size = std::min(plan_.fragment_size, response_size_ - position_);
    std::copy_n(response_.begin() + position_, chunk.size, chunk.bytes.begin());
    position_ += chunk.size;
    last_emission_ = now;
    if (position_ == response_size_) pending_ = false;
    return Status::Ok;
}
Status SimulatedObdTransport::set_values(SyntheticValues values) noexcept {
    if (pending_) return Status::Busy;
    values_ = values;
    return Status::Ok;
}
Status SimulatedObdTransport::set_plan(ResponsePlan plan) noexcept {
    if (pending_) return Status::Busy;
    if (plan.fragment_size == 0 || plan.fragment_size > kResponseLimit ||
        plan.response.size() > override_.size() || plan.delay > 60000 || plan.fragment_gap > 60000)
        return Status::InvalidRequest;
    std::copy(plan.response.begin(), plan.response.end(), override_.begin());
    override_size_ = plan.response.size();
    plan_ = plan;
    plan_.response = {}; // Store owned bytes, never a borrowed fixture view.
    return Status::Ok;
}
void SimulatedObdTransport::generate() noexcept {
    response_size_ = 0;
    if (plan_.override_response) {
        std::copy_n(override_.begin(), override_size_, response_.begin());
        response_size_ = override_size_;
        return;
    }
    const auto append_byte = [this](std::uint8_t byte) {
        constexpr char digits[] = "0123456789ABCDEF";
        response_[response_size_++] = digits[byte >> 4];
        response_[response_size_++] = digits[byte & 15];
        response_[response_size_++] = ' ';
    };
    append_byte(0x41); append_byte(request_.pid);
    switch (request_.pid) {
    case 0x00:
        append_byte(static_cast<std::uint8_t>(values_.bitmap >> 24));
        append_byte(static_cast<std::uint8_t>(values_.bitmap >> 16));
        append_byte(static_cast<std::uint8_t>(values_.bitmap >> 8));
        append_byte(static_cast<std::uint8_t>(values_.bitmap)); break;
    case 0x05: append_byte(values_.coolant); break;
    case 0x0c: append_byte(static_cast<std::uint8_t>(values_.rpm_raw >> 8)); append_byte(static_cast<std::uint8_t>(values_.rpm_raw)); break;
    case 0x0d: append_byte(values_.speed); break;
    case 0x11: append_byte(values_.throttle); break;
    case 0x42: append_byte(static_cast<std::uint8_t>(values_.voltage_raw >> 8)); append_byte(static_cast<std::uint8_t>(values_.voltage_raw)); break;
    case 0x67: append_byte(0x01); append_byte(values_.coolant); append_byte(0x00); break;
    default: break; // submit validates the exact allowlist before generate.
    }
    response_[response_size_ - 1] = '\r';
    response_[response_size_++] = '>';
}
}
