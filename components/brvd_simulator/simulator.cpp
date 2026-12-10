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
    if (!connected_) return Status::Disconnected;
    if (pending_) return Status::Busy;
    if (sequence_ == std::numeric_limits<std::uint64_t>::max()) return Status::Exhausted;
    ++sequence_;
    transaction = sequence_;
    request_ = *request;
    due_ = clock_.now();
    pending_ = true;
    return Status::Ok;
}
Status SimulatedObdTransport::receive(ResponseChunk& chunk) noexcept {
    if (!connected_) return Status::Disconnected;
    if (!pending_ || clock_.now() < due_) return Status::NoResponse;
    std::string_view response;
    switch (request_.pid) {
    case 0x00: response = "41 00 08 18 80 00\r>"; break;
    case 0x05: response = "41 05 7D\r>"; break;
    case 0x0c: response = "41 0C 0C 80\r>"; break;
    case 0x0d: response = "41 0D 00\r>"; break;
    case 0x11: response = "41 11 00\r>"; break;
    case 0x42: response = "41 42 36 B0\r>"; break;
    default: return Status::InvalidRequest;
    }
    chunk = {};
    chunk.transaction = sequence_;
    chunk.size = response.size();
    std::copy(response.begin(), response.end(), chunk.bytes.begin());
    pending_ = false;
    return Status::Ok;
}
}
